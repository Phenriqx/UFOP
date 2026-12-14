#include "../../gui/main_window.hpp"
#include "../../gui/demo_stock.hpp"
#include "../../gui/quote_dialog.hpp"
#include "../../gui/theme.hpp"

#include <QAbstractItemModel>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QFormLayout>
#include <QListView>
#include <QPixmap>
#include <QProgressBar>
#include <QToolButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QLabel>
#include <QLineEdit>
#include <QTableWidgetItem>
#include <QPushButton>
#include <QProcess>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <functional>
#include <string>
#include <vector>

namespace {
StockServicePtr createKilogramStock() // fornece um catalogo decimal somente para os testes da janela
{
    const StockPermissionCheck permission = [](const std::string& actor, StockAction action) {
        switch (action) {
            case StockAction::Query:
                return actor == "leitor";
            case StockAction::Receipt:
            case StockAction::Withdrawal:
                return actor == "estoquista";
            case StockAction::Adjustment:
                return actor == "gestor";
        }
        return false;
    };

    const std::vector<InitialStockItem> catalog = {{{"areia", "Areia", "kg", 3}, 0.0}};
    return createInMemoryStockService(permission, catalog);
}

StockServicePtr unavailableStock() // simula falha ao criar o servico de estoque
{
    return StockServicePtr{};
}

bool chooseQuotePdf(QPushButton& issue, const QString& path) {
    bool opened = false;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &issue, [&] {
        QDialog* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (modal == nullptr) {
            return;
        }
        timer.stop();
        QFileDialog* file = qobject_cast<QFileDialog*>(modal);
        if (file != nullptr) {
            opened = true;
            if (!path.isEmpty()) {
                file->selectFile(path);
                QMetaObject::invokeMethod(file, "accept");
                if (!file->isVisible()) {
                    return;
                }
            }
        }
        modal->reject();
    });
    timer.start(0);
    issue.click();

    return opened;
}

QDateTime confirmQuoteSend(QPushButton& send, const QDateTime& chosen = {}) {
    QDateTime confirmed;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, &send, [&] {
        QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (dialog == nullptr) {
            return;
        }
        timer.stop();
        QDateTimeEdit* field = dialog->findChild<QDateTimeEdit*>("quoteSentAt");
        if (field == nullptr) {
            dialog->reject();
            return;
        }
        if (chosen.isValid()) {
            field->setDateTime(chosen);
        }
        confirmed = field->dateTime();
        dialog->accept();
    });
    timer.start(0);
    send.click();

    return confirmed;
}
} // namespace

class QtWindowTest : public QObject {
    Q_OBJECT

private slots:
    void quoteSimulatesStockBeforePdf() {
        StockServicePtr stock = gui::createDemoStock();
        gui::registerDemoProduct(*stock, {"areia", "Areia", "kg", 3});
        QVERIFY(stock->recordReceipt({"areia", 2.125, "NF"}, "estoquista").success);
        gui::QuoteDialog quote(stock, QStringLiteral("Loja"), nullptr);
        QPalette darkPalette = quote.palette();
        darkPalette.setColor(QPalette::Window, QColor("#1e1e1e"));
        quote.setPalette(darkPalette);
        quote.setStyleSheet(gui::theme::styleSheet());
        quote.show();

        QPushButton* simulate = quote.findChild<QPushButton*>("simulateQuoteStock");
        QLineEdit* search = quote.findChild<QLineEdit*>("quoteSearch");
        QPushButton* find = quote.findChild<QPushButton*>("quoteSearchButton");
        QLineEdit* price = quote.findChild<QLineEdit*>("quoteSalePrice");
        QPushButton* setPrice = quote.findChild<QPushButton*>("setQuoteSalePrice");
        QDoubleSpinBox* quantity = quote.findChild<QDoubleSpinBox*>("quoteQuantity");
        QPushButton* add = quote.findChild<QPushButton*>("addQuoteItem");
        QTableWidget* draftItems = quote.findChild<QTableWidget*>("quoteItems");
        QLabel* quoteStatus = quote.findChild<QLabel*>("quoteStatus");
        QVERIFY(simulate && search && find && price && setPrice && quantity && add && draftItems && quoteStatus);
        QVERIFY(!simulate->isEnabled());

        const std::function<void(const QString&, double)> addProduct = [&](const QString& code, double count) {
            search->setText(code);
            QTest::mouseClick(find, Qt::LeftButton);
            price->setText(QStringLiteral("10,00"));
            QTest::mouseClick(setPrice, Qt::LeftButton);
            quantity->setValue(count);
            QTest::mouseClick(add, Qt::LeftButton);
        };
        addProduct(QStringLiteral("cimento-cp2"), 30);
        addProduct(QStringLiteral("areia"), 2.126);
        QCOMPARE(draftItems->rowCount(), 2);
        QVERIFY(simulate->isEnabled());

        QString summary;
        QStringList cells;
        QColor dialogBackground;
        QColor summaryText;
        const std::function<void()> runSimulation = [&] {
            summary.clear();
            cells.clear();
            QTimer::singleShot(0, &quote, [&] {
                QDialog* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if (!dialog) {
                    return;
                }
                QLabel* label = dialog->findChild<QLabel*>("quoteAvailabilitySummary");
                QTableWidget* results = dialog->findChild<QTableWidget*>("quoteAvailabilityItems");
                if (dialog->objectName() == "quoteAvailabilityDialog" && label && results &&
                    results->rowCount() == 2 && results->columnCount() == 6) {
                    summary = label->text();
                    dialogBackground = dialog->grab().toImage().pixelColor(2, 2);
                    summaryText = label->palette().color(QPalette::WindowText);
                    for (int row = 0; row < results->rowCount(); ++row) {
                        for (int column = 1; column < results->columnCount(); ++column) {
                            cells.append(results->item(row, column)->text());
                        }
                    }
                }
                dialog->reject();
            });
            QTest::mouseClick(simulate, Qt::LeftButton);
        };
        runSimulation();
        QVERIFY(summary.contains(QStringLiteral("1 de 2")));
        QVERIFY(dialogBackground.lightness() >= 240 && summaryText.lightness() <= 65);
        QCOMPARE(cells, QStringList({"saco", "30", "40", "10", "Disponível", "kg", "2,126", "2,125",
                                     "-0,001", "Insuficiente"}));
        QCOMPARE(draftItems->rowCount(), 2);
        QCOMPARE(quoteStatus->text(), QStringLiteral("Novo rascunho"));
        QCOMPARE(gui::demoMovementHistory(*stock).size(), 1U);

        QVERIFY(stock->recordWithdrawal({"cimento-cp2", 20, "pedido", WithdrawalPurpose::ORDER}, "estoquista")
                    .success);
        runSimulation();
        QVERIFY(summary.contains(QStringLiteral("0 de 2")));
        QCOMPARE(cells.value(2), QStringLiteral("20"));
        QCOMPARE(cells.value(3), QStringLiteral("-10"));
        QCOMPARE(cells.value(4), QStringLiteral("Insuficiente"));
        QCOMPARE(gui::demoMovementHistory(*stock).size(), 2U);
    }

    void coveringCalculatorRoundsWholePackages() {
        QCOMPARE(gui::coveringPackages(23000, 2000, 1000).value_or(0), 13);
        QCOMPARE(gui::coveringPackages(10000, 2200, 1000).value_or(0), 5);
        QCOMPARE(gui::coveringPackages(10001, 2200, 1000).value_or(0), 6);
        QCOMPARE(gui::coveringPackages(1000, 333, 125).value_or(0), 4);
        QCOMPARE(gui::coveringPackages(1, 1500, 0).value_or(0), 1);
        QCOMPARE(gui::coveringPackages(1000000000000, 1000, 0).value_or(0), 1000000000);
    }

    void coveringCalculatorRejectsInvalidOrExcessiveAmounts() {
        QVERIFY(!gui::coveringPackages(0, 2000, 1000));
        QVERIFY(!gui::coveringPackages(-1, 2000, 1000));
        QVERIFY(!gui::coveringPackages(23000, 0, 1000));
        QVERIFY(!gui::coveringPackages(23000, -1, 1000));
        QVERIFY(!gui::coveringPackages(23000, 2000, -1));
        QVERIFY(!gui::coveringPackages(23000, 2000, 10001));
        QVERIFY(!gui::coveringPackages(1000000000001, 2000, 0));
        QVERIFY(!gui::coveringPackages(23000, 1000000000001, 0));
        QVERIFY(!gui::coveringPackages(1000000000000, 1, 10000));
    }

    void coveringCalculatorAddsQuotationItemWithoutChangingStock() {
        const StockServicePtr stock = createInMemoryStockService(
            [](const std::string&, StockAction action) {
                return action == StockAction::Query;
            },
            {{{"piso", "Piso ceramico (caixa)", "unidade", 0}, 20}, {{"areia", "Areia", "kg", 3}, 20}});
        gui::QuoteDialog quote(stock, QStringLiteral("Loja Exemplo"), nullptr);
        QPalette darkPalette = quote.palette();
        darkPalette.setColor(QPalette::Window, QColor("#1e1e1e"));
        quote.setPalette(darkPalette);
        quote.setStyleSheet(gui::theme::styleSheet());
        quote.show();
        QLineEdit* search = quote.findChild<QLineEdit*>("quoteSearch");
        QPushButton* find = quote.findChild<QPushButton*>("quoteSearchButton");
        QPushButton* calculate = quote.findChild<QPushButton*>("calculateCovering");
        QLineEdit* price = quote.findChild<QLineEdit*>("quoteSalePrice");
        QPushButton* setPrice = quote.findChild<QPushButton*>("setQuoteSalePrice");
        QTableWidget* items = quote.findChild<QTableWidget*>("quoteItems");
        QLabel* feedback = quote.findChild<QLabel*>("quoteFeedback");
        QVERIFY(search && find && calculate && price && setPrice && items && feedback);

        QVERIFY(!calculate->isEnabled());
        search->setText("areia");
        find->click();
        QVERIFY(!calculate->isEnabled());
        search->setText("piso");
        find->click();
        QVERIFY(calculate->isEnabled());

        bool fieldsFound = false;
        bool invalidBlocked = false;
        bool validEnabled = false;
        QColor calculatorBackground;
        QColor calculatorText;
        QString preview;
        const std::function<void(bool)> runCalculator = [&](bool confirm) {
            QTimer::singleShot(0, &quote, [&, confirm] {
                QDialog* modal = quote.findChild<QDialog*>("coveringCalculator");
                if (modal == nullptr) {
                    return;
                }
                QDoubleSpinBox* area = modal->findChild<QDoubleSpinBox*>("coveringArea");
                QDoubleSpinBox* coverage = modal->findChild<QDoubleSpinBox*>("coveringCoverage");
                QDoubleSpinBox* waste = modal->findChild<QDoubleSpinBox*>("coveringWaste");
                QLabel* result = modal->findChild<QLabel*>("coveringResult");
                QPushButton* add = modal->findChild<QPushButton*>("addCalculatedCovering");
                fieldsFound = area && coverage && waste && result && add;
                if (fieldsFound) {
                    invalidBlocked = !add->isEnabled();
                    area->setValue(23);
                    coverage->setValue(2);
                    waste->setValue(10);
                    preview = result->text();
                    validEnabled = add->isEnabled();
                    calculatorBackground = modal->grab().toImage().pixelColor(2, 2);
                    calculatorText = result->palette().color(QPalette::WindowText);
                    if (confirm && validEnabled) {
                        add->click();
                        return;
                    }
                }
                modal->reject();
            });
            calculate->click();
        };
        runCalculator(false);
        QVERIFY(fieldsFound && invalidBlocked && validEnabled);
        QVERIFY(calculatorBackground.lightness() >= 240);
        QVERIFY(calculatorText.lightness() <= 65);
        QCOMPARE(preview, QStringLiteral("Caixas necessárias: 13"));
        QCOMPARE(items->rowCount(), 0);

        runCalculator(true);
        QCOMPARE(items->rowCount(), 0);
        QVERIFY(feedback->text().contains("sem preço"));

        price->setFocus();
        QTest::keyClicks(price, "25,001");
        QTest::mouseClick(setPrice, Qt::LeftButton);
        QVERIFY(feedback->text().contains("sem separador de milhares"));
        QCOMPARE(price->text(), QStringLiteral("25,001"));
        price->selectAll();
        QTest::keyClicks(price, "25,00");
        QTest::mouseClick(setPrice, Qt::LeftButton);
        runCalculator(true);
        QCOMPARE(items->rowCount(), 1);
        QCOMPARE(items->item(0, 1)->text(), QStringLiteral("13"));
        QCOMPARE(items->item(0, 4)->text(), QStringLiteral("R$ 325,00"));

        QLineEdit* customer = quote.findChild<QLineEdit*>("quoteCustomerName");
        QPushButton* registerCustomer = quote.findChild<QPushButton*>("registerQuoteCustomer");
        QPushButton* issue = quote.findChild<QPushButton*>("issueQuotePdf");
        QPushButton* send = quote.findChild<QPushButton*>("recordQuoteSend");
        QComboBox* customers = quote.findChild<QComboBox*>("quoteCustomerBox");
        QVERIFY(customer && registerCustomer && issue && send && customers);
        QVERIFY(!chooseQuotePdf(*issue, {}));
        QVERIFY(feedback->text().contains("Cadastrar cliente"));
        QCOMPARE(quote.focusWidget(), static_cast<QWidget*>(customer));
        customer->setText("Cliente de teste");
        registerCustomer->click();
        customers->setCurrentIndex(0);
        QVERIFY(!chooseQuotePdf(*issue, {}));
        QVERIFY(feedback->text().contains("Selecione um cliente"));
        QCOMPARE(quote.focusWidget(), static_cast<QWidget*>(customers));
        customers->setCurrentIndex(1);
        const QTemporaryDir pdfDirectory;
        QVERIFY(pdfDirectory.isValid());
        const QString pdfPath = pdfDirectory.filePath("revestimentos.pdf");
        QVERIFY(chooseQuotePdf(*issue, pdfPath));
        QVERIFY(QFileInfo(pdfPath).size() > 0);
        QVERIFY(confirmQuoteSend(*send).isValid());
        QVERIFY(!calculate->isEnabled());

        const QueryResult<StockPosition> position = stock->query({"piso", ""}, "leitor");
        QVERIFY(position.status == QueryStatus::SUCCESS);
        QCOMPARE(position.items.at(0).recordedBalance, 20.0);
    }

    void quoteKeepsFirstPriceAndReusesCustomer() {
        gui::MainWindow window(gui::createDemoStock);
        window.show();
        QPushButton* open = window.findChild<QPushButton*>("openQuotesButton");
        QVERIFY(open);
        QTest::mouseClick(open, Qt::LeftButton);

        QLineEdit* name = window.findChild<QLineEdit*>("quoteCustomerName");
        QPushButton* registerCustomer = window.findChild<QPushButton*>("registerQuoteCustomer");
        QComboBox* customers = window.findChild<QComboBox*>("quoteCustomerBox");
        QLineEdit* search = window.findChild<QLineEdit*>("quoteSearch");
        QPushButton* find = window.findChild<QPushButton*>("quoteSearchButton");
        QComboBox* products = window.findChild<QComboBox*>("quoteProducts");
        QLineEdit* price = window.findChild<QLineEdit*>("quoteSalePrice");
        QPushButton* setPrice = window.findChild<QPushButton*>("setQuoteSalePrice");
        QDoubleSpinBox* quantity = window.findChild<QDoubleSpinBox*>("quoteQuantity");
        QPushButton* add = window.findChild<QPushButton*>("addQuoteItem");
        QPushButton* save = window.findChild<QPushButton*>("saveQuoteDraft");
        QPushButton* newDraft = window.findChild<QPushButton*>("newQuoteDraft");
        QTableWidget* items = window.findChild<QTableWidget*>("quoteItems");
        QLabel* feedback = window.findChild<QLabel*>("quoteFeedback");
        QVERIFY(name && registerCustomer && customers && search && find && products && price && setPrice &&
                quantity && add && save && newDraft && items && feedback);

        search->setText("cimento-cp2");
        QTest::mouseClick(find, Qt::LeftButton);
        QCOMPARE(products->count(), 1);
        QTest::mouseClick(add, Qt::LeftButton);
        QCOMPARE(items->rowCount(), 0);
        QVERIFY(feedback->text().contains("sem preço"));
        price->setFocus();
        QTest::keyClicks(price, "38.90");
        QTest::mouseClick(setPrice, Qt::LeftButton);
        quantity->setValue(6);
        QTest::mouseClick(add, Qt::LeftButton);

        name->setText("Loja Exemplo");
        QTest::mouseClick(registerCustomer, Qt::LeftButton);
        QCOMPARE(customers->currentText(), QStringLiteral("Loja Exemplo"));
        QCOMPARE(items->rowCount(), 1);
        search->setText("cimento");
        QTest::mouseClick(find, Qt::LeftButton);
        QCOMPARE(products->count(), 1);
        price->setText("42,00");
        QTest::mouseClick(setPrice, Qt::LeftButton);
        quantity->setValue(5);
        QTest::mouseClick(add, Qt::LeftButton);
        QCOMPARE(items->rowCount(), 1);
        QCOMPARE(items->item(0, 1)->text(), QStringLiteral("11"));
        QCOMPARE(items->item(0, 3)->text(), QStringLiteral("R$ 38,90"));
        QCOMPARE(items->item(0, 4)->text(), QStringLiteral("R$ 427,90"));

        QTest::mouseClick(save, Qt::LeftButton);
        QTest::mouseClick(newDraft, Qt::LeftButton);
        QCOMPARE(items->rowCount(), 0);
        QVERIFY(customers->findText("Loja Exemplo") >= 0);
        QTest::mouseClick(add, Qt::LeftButton);
        QCOMPARE(items->rowCount(), 1);
        QCOMPARE(items->item(0, 3)->text(), QStringLiteral("R$ 42,00"));
    }

    void quoteIssuesCurrentPdfAndLocksFirstSentVersion() {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        gui::MainWindow window(gui::createDemoStock, nullptr, nullptr, gui::demoMovementHistory);
        window.show();
        QPushButton* open = window.findChild<QPushButton*>("openQuotesButton");
        QVERIFY(open);
        open->click();

        QDateTimeEdit* requestedAt = window.findChild<QDateTimeEdit*>("quoteRequestedAt");
        QLineEdit* name = window.findChild<QLineEdit*>("quoteCustomerName");
        QPushButton* registerCustomer = window.findChild<QPushButton*>("registerQuoteCustomer");
        QLineEdit* search = window.findChild<QLineEdit*>("quoteSearch");
        QPushButton* find = window.findChild<QPushButton*>("quoteSearchButton");
        QLineEdit* price = window.findChild<QLineEdit*>("quoteSalePrice");
        QPushButton* setPrice = window.findChild<QPushButton*>("setQuoteSalePrice");
        QDoubleSpinBox* quantity = window.findChild<QDoubleSpinBox*>("quoteQuantity");
        QPushButton* add = window.findChild<QPushButton*>("addQuoteItem");
        QPushButton* save = window.findChild<QPushButton*>("saveQuoteDraft");
        QPushButton* newDraft = window.findChild<QPushButton*>("newQuoteDraft");
        QPushButton* openSaved = window.findChild<QPushButton*>("openSavedQuote");
        QComboBox* savedQuotes = window.findChild<QComboBox*>("savedQuotes");
        QTableWidget* items = window.findChild<QTableWidget*>("quoteItems");
        QDoubleSpinBox* editedQuantity = window.findChild<QDoubleSpinBox*>("quoteEditedQuantity");
        QPushButton* change = window.findChild<QPushButton*>("changeQuoteQuantity");
        QPushButton* issue = window.findChild<QPushButton*>("issueQuotePdf");
        QPushButton* send = window.findChild<QPushButton*>("recordQuoteSend");
        QLabel* status = window.findChild<QLabel*>("quoteStatus");
        QLabel* feedback = window.findChild<QLabel*>("quoteFeedback");
        QVERIFY(requestedAt && name && registerCustomer && search && find && price && setPrice &&
                quantity && add && save && newDraft && openSaved && savedQuotes && items && editedQuantity &&
                change && issue && send &&
                status && feedback);

        const QDateTime requested = QDateTime::fromSecsSinceEpoch(QDateTime::currentSecsSinceEpoch() / 60 * 60)
                                        .addSecs(-30 * 60);
        requestedAt->setDateTime(requested);
        name->setText("Loja <Exemplo> & Cia");
        registerCustomer->click();
        QVERIFY(!chooseQuotePdf(*issue, {}));
        QVERIFY(feedback->text().contains("Adicione pelo menos um item"));
        search->setText("cimento");
        find->click();
        price->setText("38,90");
        setPrice->click();
        quantity->setValue(6);
        add->click();
        quantity->setValue(5);
        add->click();
        save->click();
        QVERIFY(feedback->text().contains("salvo"));
        const QDateTime tomorrow = requested.addDays(1);
        requestedAt->setDateTime(tomorrow);
        QVERIFY(!chooseQuotePdf(*issue, {}));
        QVERIFY(feedback->text().contains("anteriores à emissão"));
        QVERIFY(!send->isEnabled());
        requestedAt->setDateTime(requested);

        QComboBox* actions = window.findChild<QComboBox*>("actionBox");
        QLineEdit* stockQuantity = window.findChild<QLineEdit*>("quantityEdit");
        QLineEdit* reason = window.findChild<QLineEdit*>("referenceEdit");
        QPushButton* execute = window.findChild<QPushButton*>("executeButton");
        QTableWidget* stock = window.findChild<QTableWidget*>("stockTable");
        QLabel* movements = window.findChild<QLabel*>("movementTotalValue");
        QVERIFY(actions && stockQuantity && reason && execute && stock && movements);
        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Adjustment)));
        stockQuantity->setText("10");
        reason->setText("Contagem para a emissão");
        execute->click();
        QCOMPARE(stock->item(0, 2)->text(), QStringLiteral("10"));
        QCOMPARE(movements->text(), QStringLiteral("1"));

        QVERIFY(!chooseQuotePdf(*issue, {}));
        QVERIFY(feedback->text().contains("Cimento CP-II"));
        QVERIFY(feedback->text().contains("11"));
        QVERIFY(feedback->text().contains("10"));
        QVERIFY(!send->isEnabled());

        items->selectRow(0);
        editedQuantity->setValue(10);
        change->click();
        const QString firstPath = folder.filePath("orcamento.pdf");
        QVERIFY(chooseQuotePdf(*issue, firstPath));
        QFile firstPdf(firstPath);
        QVERIFY(firstPdf.open(QIODevice::ReadOnly));
        QCOMPARE(firstPdf.read(5), QByteArray("%PDF-"));
        QVERIFY(send->isEnabled());
        QVERIFY(status->text().contains("Envio não registrado"));
        QVERIFY(status->text().contains("PDF versão 1"));
        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Query)));
        execute->click();
        QCOMPARE(stock->item(0, 2)->text(), QStringLiteral("10"));
        QCOMPARE(movements->text(), QStringLiteral("1"));

        items->selectRow(0);
        editedQuantity->setValue(9);
        change->click();
        QVERIFY(!send->isEnabled());
        const QString revisedPath = folder.filePath("orcamento-revisado.pdf");
        QVERIFY(chooseQuotePdf(*issue, revisedPath));
        QVERIFY(QFile::exists(revisedPath));
        QVERIFY(status->text().contains("PDF versão 2"));
        const QString extractor = QStandardPaths::findExecutable("pdftotext");
        if (!extractor.isEmpty()) {
            QProcess process;
            process.start(extractor, {"-layout", revisedPath, "-"});
            QVERIFY(process.waitForFinished());
            QCOMPARE(process.exitCode(), 0);
            const QString pdfText = QString::fromUtf8(process.readAllStandardOutput());
            const QString emissionDate = QDate::currentDate().toString("dd/MM/yyyy");
            for (const QString& expected : {
                     QStringLiteral("Loja de demonstração"), QStringLiteral("Orçamento 1 · Versão 2"),
                     emissionDate, QStringLiteral("Loja <Exemplo> & Cia"), QStringLiteral("Cimento CP-II"),
                     QStringLiteral("saco"), QStringLiteral("R$ 38,90"), QStringLiteral("R$ 350,10"),
                     QStringLiteral("Total: R$ 350,10")}) {
                QVERIFY2(pdfText.contains(expected), qPrintable(pdfText));
            }
            QVERIFY2(pdfText.simplified().contains("Cimento CP-II 9 saco"), qPrintable(pdfText));
        }

        QCOMPARE(confirmQuoteSend(*send, tomorrow), tomorrow);
        QVERIFY(feedback->text().contains("momento atual"));
        QVERIFY(send->isEnabled() && requestedAt->isEnabled());
        const QDateTime sentAt = confirmQuoteSend(*send);
        QVERIFY(sentAt.isValid());
        const qint64 elapsed = requested.secsTo(sentAt) / 60;
        QVERIFY(elapsed >= 30);
        QVERIFY(status->text().contains(QStringLiteral("%1 min").arg(elapsed)));
        QVERIFY(!requestedAt->isEnabled() && !add->isEnabled() && !save->isEnabled() &&
                !issue->isEnabled() && !send->isEnabled());
        items->selectRow(0);
        QVERIFY(!change->isEnabled());
        QCOMPARE(items->item(0, 1)->text(), QStringLiteral("9"));

        newDraft->click();
        QVERIFY(requestedAt->isEnabled());
        savedQuotes->setCurrentIndex(savedQuotes->findData(1));
        openSaved->click();
        QVERIFY(status->text().contains("Versão 2 enviada"));
        QVERIFY(!send->isEnabled() && !requestedAt->isEnabled());
    }

    void stockFlow() // verifica o fluxo completo pelos componentes e sinais da janela
    {
        gui::MainWindow window(gui::createDemoStock);
        window.show();
        QCoreApplication::processEvents();
        QComboBox* actions = window.findChild<QComboBox*>("actionBox");
        QLineEdit* code = window.findChild<QLineEdit*>("codeEdit");
        QLineEdit* quantity = window.findChild<QLineEdit*>("quantityEdit");
        QLineEdit* reference = window.findChild<QLineEdit*>("referenceEdit");
        QLineEdit* name = window.findChild<QLineEdit*>("nameEdit");
        QComboBox* purpose = window.findChild<QComboBox*>("purposeBox");
        QPushButton* execute = window.findChild<QPushButton*>("executeButton");
        QPushButton* reset = window.findChild<QPushButton*>("resetButton");
        QTableWidget* table = window.findChild<QTableWidget*>("stockTable");
        QLabel* feedback = window.findChild<QLabel*>("feedbackLabel");
        QVERIFY(actions && code && quantity && reference && name && purpose && execute && reset && table &&
                feedback);
        QSignalSpy spy(&window, &gui::MainWindow::feedbackChanged);
        QVERIFY(spy.isValid());
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("40"));
        QVERIFY(name->isVisible() && !quantity->isVisible());

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Receipt)));
        QVERIFY(!name->isVisible() && quantity->isVisible() && !purpose->isVisible());
        quantity->setText("60");
        reference->setText("NF 1523");
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(spy.size(), qsizetype(1));
        QVERIFY(spy.last().at(0).toBool());
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("100"));

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Withdrawal)));
        QVERIFY(purpose->isVisible());
        quantity->setText("12");
        reference->setText("pedido 884");
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("88"));

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Adjustment)));
        quantity->setText("84");
        reference->setText("contagem");
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("84"));

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Withdrawal)));
        quantity->setText("100");
        reference->setText("pedido 885");
        QTest::mouseClick(execute, Qt::LeftButton);
        QVERIFY(!spy.last().at(0).toBool());
        QCOMPARE(feedback->property("state").toString(), QStringLiteral("error"));
        QCOMPARE(table->rowCount(), 0);

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Query)));
        code->clear();
        name->setText("cimento");
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("84"));
        QCOMPARE(feedback->property("state").toString(), QStringLiteral("success"));

        QTest::mouseClick(reset, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("40"));
    }

    void registerProductAndReceiveStock() {
        gui::MainWindow window(gui::createDemoStock, nullptr, gui::registerDemoProduct);
        window.show();
        QComboBox* actions = window.findChild<QComboBox*>("actionBox");
        QLineEdit* code = window.findChild<QLineEdit*>("codeEdit");
        QLineEdit* name = window.findChild<QLineEdit*>("nameEdit");
        QLineEdit* quantity = window.findChild<QLineEdit*>("quantityEdit");
        QLineEdit* reference = window.findChild<QLineEdit*>("referenceEdit");
        QPushButton* execute = window.findChild<QPushButton*>("executeButton");
        QPushButton* reset = window.findChild<QPushButton*>("resetButton");
        QTableWidget* table = window.findChild<QTableWidget*>("stockTable");
        QLabel* feedback = window.findChild<QLabel*>("feedbackLabel");
        QVERIFY(actions && code && name && quantity && reference && execute && reset && table && feedback);

        const int registration = actions->findText(QStringLiteral("Cadastrar produto"));
        QVERIFY(registration >= 0);
        actions->setCurrentIndex(registration);
        QComboBox* unit = window.findChild<QComboBox*>("unitBox");
        QVERIFY(unit && unit->isVisible() && name->isVisible());
        QVERIFY(!quantity->isVisible() && !reference->isVisible());
        QCOMPARE(unit->count(), 3);
        QVERIFY(unit->findText(QStringLiteral("saco")) >= 0);
        QVERIFY(unit->findText(QStringLiteral("unidade")) >= 0);
        const int kilograms = unit->findText(QStringLiteral("kg"));
        QVERIFY(kilograms >= 0);
        code->setText(QStringLiteral(" areia-fina "));
        name->setText(QStringLiteral("Areia fina"));
        unit->setCurrentIndex(kilograms);
        QTest::keyClick(name, Qt::Key_Return);

        QCOMPARE(feedback->property("state").toString(), QStringLiteral("success"));
        QVERIFY(feedback->text().contains(QStringLiteral("Produto cadastrado")));
        QCOMPARE(actions->currentText(), QStringLiteral("Consultar estoque"));
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 0)->text(), QStringLiteral("areia-fina"));
        QCOMPARE(table->item(0, 1)->text(), QStringLiteral("Areia fina"));
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("0"));
        QCOMPARE(table->item(0, 3)->text(), QStringLiteral("kg"));

        code->clear();
        name->setText(QStringLiteral("Areia fina"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 0)->text(), QStringLiteral("areia-fina"));

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Receipt)));
        code->setText(QStringLiteral("areia-fina"));
        quantity->setText(QStringLiteral("1,251"));
        reference->setText(QStringLiteral("NF 123"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(feedback->property("state").toString(), QStringLiteral("success"));
        QVERIFY(feedback->text().contains(QStringLiteral("MOV-1")));
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("1.251"));

        QTest::mouseClick(reset, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 0)->text(), QStringLiteral("cimento-cp2"));
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("40"));

        code->setText(QStringLiteral("areia-fina"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 0);

        actions->setCurrentIndex(registration);
        code->setText(QStringLiteral("areia-fina"));
        name->setText(QStringLiteral("Areia fina"));
        unit->setCurrentIndex(kilograms);
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(feedback->property("state").toString(), QStringLiteral("success"));
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("0"));
    }

    void registrationRejectionPreservesCatalog_data() {
        QTest::addColumn<QString>("enteredCode");
        QTest::addColumn<QString>("enteredName");
        QTest::addColumn<QString>("expectedMessage");
        QTest::newRow("invalid code") << QStringLiteral("-1") << QStringLiteral("Areia fina")
                                     << QStringLiteral("Dados do produto invalidos");
        QTest::newRow("empty name") << QStringLiteral("areia-fina") << QStringLiteral(" ")
                                   << QStringLiteral("Dados do produto invalidos");
        QTest::newRow("duplicate after trimming") << QStringLiteral(" cimento-cp2 ")
                                                  << QStringLiteral("Outro produto")
                                                  << QStringLiteral("Codigo duplicado");
    }

    void registrationRejectionPreservesCatalog() {
        QFETCH(QString, enteredCode);
        QFETCH(QString, enteredName);
        QFETCH(QString, expectedMessage);

        gui::MainWindow window(gui::createDemoStock, nullptr, gui::registerDemoProduct);
        window.show();
        QComboBox* actions = window.findChild<QComboBox*>("actionBox");
        QLineEdit* code = window.findChild<QLineEdit*>("codeEdit");
        QLineEdit* name = window.findChild<QLineEdit*>("nameEdit");
        QComboBox* unit = window.findChild<QComboBox*>("unitBox");
        QPushButton* execute = window.findChild<QPushButton*>("executeButton");
        QLabel* feedback = window.findChild<QLabel*>("feedbackLabel");
        QTableWidget* table = window.findChild<QTableWidget*>("stockTable");
        QVERIFY(actions && code && name && unit && execute && feedback && table);

        actions->setCurrentIndex(actions->findText(QStringLiteral("Cadastrar produto")));
        code->setText(enteredCode);
        name->setText(enteredName);
        unit->setCurrentText(QStringLiteral("unidade"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(feedback->property("state").toString(), QStringLiteral("error"));
        QVERIFY(feedback->text().contains(expectedMessage));
        QCOMPARE(actions->currentText(), QStringLiteral("Cadastrar produto"));
        QCOMPARE(code->text(), enteredCode);
        QCOMPARE(name->text(), enteredName);
        QCOMPARE(unit->currentText(), QStringLiteral("unidade"));

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Query)));
        code->setText(QStringLiteral("areia-fina"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 0);
        code->setText(QStringLiteral("cimento-cp2"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 1)->text(), QStringLiteral("Cimento CP-II"));
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("40"));
        QCOMPARE(table->item(0, 3)->text(), QStringLiteral("saco"));
    }

    void fieldsMatchOperation() // verifica campos, rotulos e perfis simulados por operacao
    {
        gui::MainWindow window(gui::createDemoStock);
        window.show();
        QCoreApplication::processEvents();

        QComboBox* actions = window.findChild<QComboBox*>("actionBox");
        QComboBox* purpose = window.findChild<QComboBox*>("purposeBox");
        QLineEdit* name = window.findChild<QLineEdit*>("nameEdit");
        QLineEdit* quantity = window.findChild<QLineEdit*>("quantityEdit");
        QLineEdit* reference = window.findChild<QLineEdit*>("referenceEdit");
        QLabel* quantityLabel = window.findChild<QLabel*>("quantityLabel");
        QLabel* referenceLabel = window.findChild<QLabel*>("referenceLabel");
        QLabel* roleLabel = window.findChild<QLabel*>("roleLabel");
        QLabel* feedback = window.findChild<QLabel*>("feedbackLabel");
        QVERIFY(actions && purpose && name && quantity && reference);
        QVERIFY(quantityLabel && referenceLabel && roleLabel && feedback);

        QVERIFY(name->isVisible());
        QVERIFY(!quantity->isVisible() && !reference->isVisible() && !purpose->isVisible());
        QCOMPARE(roleLabel->text(), QStringLiteral("Perfil simulado: Leitor"));

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Receipt)));
        QVERIFY(!name->isVisible() && quantity->isVisible() && reference->isVisible());
        QVERIFY(!purpose->isVisible());
        QCOMPARE(quantityLabel->text(), QStringLiteral("Quantidade"));
        QCOMPARE(referenceLabel->text(), QStringLiteral("Referência fiscal"));
        QCOMPARE(roleLabel->text(), QStringLiteral("Perfil simulado: Estoquista"));

        quantity->setText(QStringLiteral("12"));
        reference->setText(QStringLiteral("NF 1"));
        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Withdrawal)));
        QVERIFY(purpose->isVisible());
        QCOMPARE(referenceLabel->text(), QStringLiteral("Referência da retirada"));
        QVERIFY(quantity->text().isEmpty() && reference->text().isEmpty());
        QCOMPARE(feedback->property("state").toString(), QStringLiteral("neutral"));

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Adjustment)));
        QVERIFY(!purpose->isVisible());
        QCOMPARE(quantityLabel->text(), QStringLiteral("Contagem física"));
        QCOMPARE(referenceLabel->text(), QStringLiteral("Justificativa"));
        QCOMPARE(roleLabel->text(), QStringLiteral("Perfil simulado: Gestor"));

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Query)));
        QVERIFY(name->isVisible());
        QVERIFY(!quantity->isVisible() && !reference->isVisible());
        QCOMPARE(roleLabel->text(), QStringLiteral("Perfil simulado: Leitor"));
    }

    void rejectedInputPreservesBalance() // recusa entradas invalidas e confirma o saldo na consulta seguinte
    {
        gui::MainWindow window(gui::createDemoStock);
        window.show();
        QCoreApplication::processEvents();

        QComboBox* actions = window.findChild<QComboBox*>("actionBox");
        QLineEdit* quantity = window.findChild<QLineEdit*>("quantityEdit");
        QLineEdit* reference = window.findChild<QLineEdit*>("referenceEdit");
        QPushButton* execute = window.findChild<QPushButton*>("executeButton");
        QTableWidget* table = window.findChild<QTableWidget*>("stockTable");
        QLabel* feedback = window.findChild<QLabel*>("feedbackLabel");
        QVERIFY(actions && quantity && reference && execute && table && feedback);

        QSignalSpy spy(&window, &gui::MainWindow::feedbackChanged);
        QVERIFY(spy.isValid());
        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Receipt)));
        quantity->setText(QStringLiteral("12abc"));
        reference->setText(QStringLiteral("NF 1"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(spy.size(), qsizetype(1));
        QVERIFY(!spy.last().at(0).toBool());
        QCOMPARE(feedback->property("state").toString(), QStringLiteral("error"));
        QCOMPARE(table->rowCount(), 0);

        quantity->setText(QStringLiteral("1,5"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(spy.size(), qsizetype(2));
        QVERIFY(!spy.last().at(0).toBool());

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Query)));
        QTest::mouseClick(execute, Qt::LeftButton);
        QVERIFY(spy.last().at(0).toBool());
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("40"));
    }

    void returnKeySubmitsMovement() // Enter no formulario aciona a mesma operacao do botao
    {
        gui::MainWindow window(gui::createDemoStock);
        window.show();
        QCoreApplication::processEvents();

        QComboBox* actions = window.findChild<QComboBox*>("actionBox");
        QLineEdit* quantity = window.findChild<QLineEdit*>("quantityEdit");
        QLineEdit* reference = window.findChild<QLineEdit*>("referenceEdit");
        QTableWidget* table = window.findChild<QTableWidget*>("stockTable");
        QVERIFY(actions && quantity && reference && table);

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Receipt)));
        quantity->setText(QStringLiteral("4"));
        reference->setText(QStringLiteral("NF 1"));

        QSignalSpy spy(&window, &gui::MainWindow::feedbackChanged);
        QVERIFY(spy.isValid());
        quantity->setFocus();
        QTest::keyClick(quantity, Qt::Key_Return);
        QCOMPARE(spy.size(), qsizetype(1));
        QVERIFY(spy.last().at(0).toBool());
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("44"));
    }

    void doubleClickCopiesCode() // clique duplo na tabela preenche o codigo do produto
    {
        gui::MainWindow window(gui::createDemoStock);
        window.show();
        QCoreApplication::processEvents();

        QLineEdit* code = window.findChild<QLineEdit*>("codeEdit");
        QTableWidget* table = window.findChild<QTableWidget*>("stockTable");
        QVERIFY(code && table);
        QCOMPARE(table->rowCount(), 1);
        QVERIFY(table->item(0, 0) != nullptr);

        code->clear();
        const QRect cell = table->visualItemRect(table->item(0, 0));
        QVERIFY(!cell.isEmpty());
        QVERIFY(table->viewport()->rect().contains(cell.center()));

        QSignalSpy doubleClickSpy(table, &QTableWidget::cellDoubleClicked);
        QVERIFY(doubleClickSpy.isValid());

        // O primeiro clique prepara a celula pressionada no QAbstractItemView.
        QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier, cell.center());
        QVERIFY(code->text().isEmpty());
        QTest::mouseDClick(table->viewport(), Qt::LeftButton, Qt::NoModifier, cell.center());

        QCOMPARE(doubleClickSpy.size(), qsizetype(1));
        QCOMPARE(code->text(), QStringLiteral("cimento-cp2"));
    }

    void enterOnTableCopiesCode() // teclado ativa a linha e copia o codigo para o formulario
    {
        gui::MainWindow window(gui::createDemoStock);
        window.show();
        QCoreApplication::processEvents();

        QLineEdit* code = window.findChild<QLineEdit*>("codeEdit");
        QTableWidget* table = window.findChild<QTableWidget*>("stockTable");
        QVERIFY(code && table);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->accessibleName(), QStringLiteral("Resultados do estoque"));

        code->clear();
        table->setCurrentCell(0, 0);
        table->setFocus();

        QSignalSpy spy(table, &QTableWidget::cellActivated);
        QVERIFY(spy.isValid());
        QTest::keyClick(table, Qt::Key_Return);

        QCOMPARE(spy.size(), qsizetype(1));
        QCOMPARE(code->text(), QStringLiteral("cimento-cp2"));
    }

    void kilogramPrecision() // verifica virgula, milésimos e apresentacao de saldo grande na janela
    {
        gui::MainWindow window(createKilogramStock);
        window.show();
        QCoreApplication::processEvents();

        QComboBox* actions = window.findChild<QComboBox*>("actionBox");
        QLineEdit* code = window.findChild<QLineEdit*>("codeEdit");
        QLineEdit* quantity = window.findChild<QLineEdit*>("quantityEdit");
        QLineEdit* reference = window.findChild<QLineEdit*>("referenceEdit");
        QPushButton* execute = window.findChild<QPushButton*>("executeButton");
        QTableWidget* table = window.findChild<QTableWidget*>("stockTable");
        QVERIFY(actions && code && quantity && reference && execute && table);

        code->setText(QStringLiteral("areia"));
        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Receipt)));
        quantity->setText(QStringLiteral("1,250"));
        reference->setText(QStringLiteral("NF"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("1.25"));

        quantity->setText(QStringLiteral("0,001"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("1.251"));

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Adjustment)));
        quantity->setText(QStringLiteral("999999999,999"));
        reference->setText(QStringLiteral("contagem"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 1);
        QCOMPARE(table->item(0, 2)->text(), QStringLiteral("999999999.999"));
    }

    void unavailableServiceDisablesAction() // nao executa operacoes sem estoque disponivel
    {
        gui::MainWindow window(unavailableStock);
        window.show();
        QCoreApplication::processEvents();

        QPushButton* execute = window.findChild<QPushButton*>("executeButton");
        QPushButton* reset = window.findChild<QPushButton*>("resetButton");
        QLabel* feedback = window.findChild<QLabel*>("feedbackLabel");
        QVERIFY(execute && reset && feedback);
        QVERIFY(!execute->isEnabled());
        QCOMPARE(feedback->property("state").toString(), QStringLiteral("error"));

        QSignalSpy spy(&window, &gui::MainWindow::feedbackChanged);
        QVERIFY(spy.isValid());
        QTest::mouseClick(reset, Qt::LeftButton);
        QCOMPARE(spy.size(), qsizetype(1));
        QVERIFY(!spy.last().at(0).toBool());
        QVERIFY(!execute->isEnabled());
    }

    void regularFormsFitWithoutScroll() // evita rolagem desnecessaria na janela padrao
    {
        gui::MainWindow window(gui::createDemoStock, nullptr, gui::registerDemoProduct);
        window.resize(1080, 700);
        window.show();
        QCoreApplication::processEvents();

        QComboBox* actions = window.findChild<QComboBox*>("actionBox");
        QScrollArea* scrollArea = window.findChild<QScrollArea*>("formScrollArea");
        QLabel* feedback = window.findChild<QLabel*>("feedbackLabel");
        QVERIFY(actions && scrollArea && feedback);

        const gui::Action operations[] = {gui::Action::Query, gui::Action::Receipt, gui::Action::Adjustment,
                                          gui::Action::RegisterProduct};
        for (gui::Action operation : operations) {
            actions->setCurrentIndex(actions->findData(static_cast<int>(operation)));
            QCoreApplication::processEvents();

            QCOMPARE(scrollArea->verticalScrollBar()->maximum(), 0);
            const QRect feedbackRect(feedback->mapTo(scrollArea->viewport(), QPoint(0, 0)), feedback->size());
            QVERIFY(scrollArea->viewport()->rect().contains(feedbackRect));
        }
    }

    void formFieldsDoNotOverlap() // confere a geometria das operacoes na janela menor
    {
        gui::MainWindow window(gui::createDemoStock, nullptr, gui::registerDemoProduct);
        window.resize(860, 650);
        window.show();
        QCoreApplication::processEvents();

        QComboBox* actions = window.findChild<QComboBox*>("actionBox");
        QScrollArea* scrollArea = window.findChild<QScrollArea*>("formScrollArea");
        QWidget* formCard = window.findChild<QWidget*>("formCard");
        QFormLayout* form = window.findChild<QFormLayout*>("formLayout");
        QPushButton* execute = window.findChild<QPushButton*>("executeButton");
        QLabel* feedback = window.findChild<QLabel*>("feedbackLabel");
        QVERIFY(actions && scrollArea && formCard && form && execute && feedback);
        QCOMPARE(scrollArea->widget(), formCard);
        QVERIFY(scrollArea->widgetResizable());

        const gui::Action operations[] = {gui::Action::Query, gui::Action::Receipt, gui::Action::Withdrawal,
                                          gui::Action::Adjustment, gui::Action::RegisterProduct};
        for (gui::Action operation : operations) {
            actions->setCurrentIndex(actions->findData(static_cast<int>(operation)));
            QCoreApplication::processEvents();

            std::vector<QWidget*> visibleFields;
            for (int index = 0; index < form->count(); ++index) {
                QLayoutItem* item = form->itemAt(index);
                QWidget* field = item->widget();
                if (field != nullptr && field->isVisible()) {
                    visibleFields.push_back(field);
                }
            }

            for (std::size_t first = 0; first < visibleFields.size(); ++first) {
                QWidget* left = visibleFields[first];
                const QRect firstRect(left->mapTo(formCard, QPoint(0, 0)), left->size());
                QVERIFY(firstRect.isValid());

                for (std::size_t second = first + 1; second < visibleFields.size(); ++second) {
                    QWidget* right = visibleFields[second];
                    const QRect secondRect(right->mapTo(formCard, QPoint(0, 0)), right->size());
                    if (firstRect.intersects(secondRect)) {
                        const QByteArray message = QStringLiteral("%1 sobrepoe %2 na operacao %3")
                                                       .arg(left->objectName(), right->objectName())
                                                       .arg(static_cast<int>(operation))
                                                       .toUtf8();
                        QFAIL(message.constData());
                    }
                }
            }
        }

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Withdrawal)));
        QCoreApplication::processEvents();
        scrollArea->ensureWidgetVisible(execute, 0, 0);
        QCoreApplication::processEvents();
        const QPoint buttonCenter = execute->mapTo(scrollArea->viewport(), execute->rect().center());
        QVERIFY(scrollArea->viewport()->rect().contains(buttonCenter));

        scrollArea->ensureWidgetVisible(feedback, 0, 0);
        QCoreApplication::processEvents();
        const QRect feedbackRect(feedback->mapTo(scrollArea->viewport(), QPoint(0, 0)), feedback->size());
        QVERIFY(scrollArea->viewport()->rect().contains(feedbackRect));
    }

    void productCountUsesSingularAndPlural() // mensagem de resultado acompanha a quantidade mostrada
    {
        gui::MainWindow window(gui::createDemoStock);
        window.show();
        QCoreApplication::processEvents();

        QLabel* count = window.findChild<QLabel*>("resultCount");
        QLineEdit* code = window.findChild<QLineEdit*>("codeEdit");
        QPushButton* execute = window.findChild<QPushButton*>("executeButton");
        QVERIFY(count && code && execute);

        QCOMPARE(count->text(), QStringLiteral("1 produto exibido"));
        code->setText(QStringLiteral("codigo-inexistente"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(count->text(), QStringLiteral("0 produtos exibidos"));
    }

    void stockKpisFollowQueryResults() // indicadores acompanham os resultados reais da tabela
    {
        gui::MainWindow window(gui::createDemoStock, nullptr, gui::registerDemoProduct);
        window.show();
        QCoreApplication::processEvents();

        QComboBox* actions = window.findChild<QComboBox*>("actionBox");
        QComboBox* unit = window.findChild<QComboBox*>("unitBox");
        QLineEdit* code = window.findChild<QLineEdit*>("codeEdit");
        QLineEdit* name = window.findChild<QLineEdit*>("nameEdit");
        QLineEdit* quantity = window.findChild<QLineEdit*>("quantityEdit");
        QLineEdit* reference = window.findChild<QLineEdit*>("referenceEdit");
        QPushButton* execute = window.findChild<QPushButton*>("executeButton");
        QPushButton* reset = window.findChild<QPushButton*>("resetButton");
        QTableWidget* table = window.findChild<QTableWidget*>("stockTable");
        QLabel* displayed = window.findChild<QLabel*>("kpiDisplayedValue");
        QLabel* withStock = window.findChild<QLabel*>("kpiWithStockValue");
        QLabel* zeroBalance = window.findChild<QLabel*>("kpiZeroBalanceValue");
        QLabel* availability = window.findChild<QLabel*>("kpiAvailabilityValue");
        QProgressBar* availabilityBar = window.findChild<QProgressBar*>("kpiAvailabilityBar");
        QVERIFY(actions && unit && code && name && quantity && reference && execute && reset && table);
        QVERIFY(displayed && withStock && zeroBalance && availability && availabilityBar);

        QCOMPARE(availability->text(), QStringLiteral("100.0%"));
        QCOMPARE(availabilityBar->value(), 100);
        QCOMPARE(displayed->text(), QStringLiteral("1"));
        QCOMPARE(withStock->text(), QStringLiteral("1"));
        QCOMPARE(zeroBalance->text(), QStringLiteral("0"));

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::RegisterProduct)));
        code->setText(QStringLiteral("cimento-extra"));
        name->setText(QStringLiteral("Cimento Extra"));
        unit->setCurrentText(QStringLiteral("saco"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(displayed->text(), QStringLiteral("1"));
        QCOMPARE(withStock->text(), QStringLiteral("0"));
        QCOMPARE(zeroBalance->text(), QStringLiteral("1"));

        code->clear();
        name->setText(QStringLiteral("cimento"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 2);
        QCOMPARE(availability->text(), QStringLiteral("50.0%"));
        QCOMPARE(availabilityBar->value(), 50);
        QCOMPARE(displayed->text(), QStringLiteral("2"));
        QCOMPARE(withStock->text(), QStringLiteral("1"));
        QCOMPARE(zeroBalance->text(), QStringLiteral("1"));

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Receipt)));
        code->setText(QStringLiteral("cimento-extra"));
        quantity->setText(QStringLiteral("5"));
        reference->setText(QStringLiteral("NF 123"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(displayed->text(), QStringLiteral("1"));
        QCOMPARE(withStock->text(), QStringLiteral("1"));
        QCOMPARE(zeroBalance->text(), QStringLiteral("0"));

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Query)));
        code->clear();
        name->setText(QStringLiteral("cimento"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 2);
        QCOMPARE(displayed->text(), QStringLiteral("2"));
        QCOMPARE(withStock->text(), QStringLiteral("2"));
        QCOMPARE(zeroBalance->text(), QStringLiteral("0"));

        code->setText(QStringLiteral("inexistente"));
        name->clear();
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(table->rowCount(), 0);
        QCOMPARE(availability->text(), QStringLiteral("—"));
        QCOMPARE(availabilityBar->value(), 0);
        QCOMPARE(displayed->text(), QStringLiteral("0"));
        QCOMPARE(withStock->text(), QStringLiteral("0"));
        QCOMPARE(zeroBalance->text(), QStringLiteral("0"));

        QTest::mouseClick(reset, Qt::LeftButton);
        QCOMPARE(displayed->text(), QStringLiteral("1"));
        QCOMPARE(withStock->text(), QStringLiteral("1"));
        QCOMPARE(zeroBalance->text(), QStringLiteral("0"));
    }

    void movementKpisTrackConfirmedOperations() // resumo da sessao usa o historico confirmado
    {
        gui::MainWindow window(gui::createDemoStock, nullptr, gui::registerDemoProduct,
                               gui::demoMovementHistory);
        window.show();
        QCoreApplication::processEvents();

        QToolButton* toggle = window.findChild<QToolButton*>("movementToggle");
        QFrame* panel = window.findChild<QFrame*>("movementPanel");
        QLabel* receipts = window.findChild<QLabel*>("movementReceiptsValue");
        QLabel* withdrawals = window.findChild<QLabel*>("movementWithdrawalsValue");
        QLabel* adjustments = window.findChild<QLabel*>("movementAdjustmentsValue");
        QLabel* total = window.findChild<QLabel*>("movementTotalValue");
        QComboBox* actions = window.findChild<QComboBox*>("actionBox");
        QLineEdit* quantity = window.findChild<QLineEdit*>("quantityEdit");
        QLineEdit* reference = window.findChild<QLineEdit*>("referenceEdit");
        QPushButton* execute = window.findChild<QPushButton*>("executeButton");
        QPushButton* reset = window.findChild<QPushButton*>("resetButton");
        QVERIFY(toggle && panel && receipts && withdrawals && adjustments && total);
        QVERIFY(actions && quantity && reference && execute && reset);
        QVERIFY(toggle->isVisible());
        QVERIFY(!panel->isVisible());

        QTest::mouseClick(toggle, Qt::LeftButton);
        QVERIFY(panel->isVisible());
        QCOMPARE(total->text(), QStringLiteral("0"));

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Receipt)));
        quantity->setText(QStringLiteral("5"));
        reference->setText(QStringLiteral("NF 200"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(receipts->text(), QStringLiteral("1"));
        QCOMPARE(total->text(), QStringLiteral("1"));

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Withdrawal)));
        quantity->setText(QStringLiteral("999"));
        reference->setText(QStringLiteral("pedido 200"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(total->text(), QStringLiteral("1"));

        quantity->setText(QStringLiteral("2"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(withdrawals->text(), QStringLiteral("1"));
        QCOMPARE(total->text(), QStringLiteral("2"));

        actions->setCurrentIndex(actions->findData(static_cast<int>(gui::Action::Adjustment)));
        quantity->setText(QStringLiteral("40"));
        reference->setText(QStringLiteral("contagem"));
        QTest::mouseClick(execute, Qt::LeftButton);
        QCOMPARE(adjustments->text(), QStringLiteral("1"));
        QCOMPARE(total->text(), QStringLiteral("3"));

        QTest::mouseClick(reset, Qt::LeftButton);
        QCOMPARE(receipts->text(), QStringLiteral("0"));
        QCOMPARE(withdrawals->text(), QStringLiteral("0"));
        QCOMPARE(adjustments->text(), QStringLiteral("0"));
        QCOMPARE(total->text(), QStringLiteral("0"));

        QTest::mouseClick(toggle, Qt::LeftButton);
        QVERIFY(!panel->isVisible());
    }

    void brandingResources() // confere a marca e os recursos incorporados ao executavel
    {
        gui::MainWindow window(gui::createDemoStock);
        QLabel* brandIcon = window.findChild<QLabel*>("brandIcon");
        QVERIFY(brandIcon != nullptr);
        QVERIFY(!brandIcon->pixmap().isNull());
        QVERIFY(!window.windowIcon().isNull());
        QCOMPARE(brandIcon->accessibleName(), QStringLiteral("Logotipo da GestãoInteligente"));
        QVERIFY(!QPixmap(QStringLiteral(":/assets/chevron-down.png")).isNull());
    }

    void comboboxPopupUsesQtView() // as listas continuam acessiveis e usam o estilo Qt
    {
        gui::MainWindow window(gui::createDemoStock);
        QComboBox* actionBox = window.findChild<QComboBox*>("actionBox");
        QComboBox* purposeBox = window.findChild<QComboBox*>("purposeBox");
        QVERIFY(actionBox != nullptr);
        QVERIFY(purposeBox != nullptr);
        QVERIFY(qobject_cast<QListView*>(actionBox->view()) != nullptr);
        QVERIFY(qobject_cast<QListView*>(purposeBox->view()) != nullptr);
        QCOMPARE(actionBox->count(), 5);
        QCOMPARE(purposeBox->count(), 2);

        const QModelIndex separator = actionBox->model()->index(1, 0);
        QVERIFY(!actionBox->model()->flags(separator).testFlag(Qt::ItemIsSelectable));
        QVERIFY(!actionBox->model()->flags(separator).testFlag(Qt::ItemIsEnabled));
        QVERIFY(actionBox->view()->sizeHintForRow(1) < actionBox->view()->sizeHintForRow(0));
        QVERIFY(actionBox->view()->sizeHintForRow(1) <= 12);

        const gui::Action operations[] = {gui::Action::Query, gui::Action::Receipt,
                                          gui::Action::Withdrawal, gui::Action::Adjustment};
        for (gui::Action operation : operations) {
            const int index = actionBox->findData(static_cast<int>(operation));
            QVERIFY(index >= 0);
            QVERIFY(index != 1);
            actionBox->setCurrentIndex(index);
            QCOMPARE(actionBox->currentData().toInt(), static_cast<int>(operation));
        }

        QFrame* actionPopup = qobject_cast<QFrame*>(actionBox->view()->parentWidget());
        QFrame* purposePopup = qobject_cast<QFrame*>(purposeBox->view()->parentWidget());
        QVERIFY(actionPopup != nullptr);
        QVERIFY(purposePopup != nullptr);
        QCOMPARE(actionPopup->frameShape(), QFrame::NoFrame);
        QCOMPARE(purposePopup->frameShape(), QFrame::NoFrame);
        QVERIFY(actionPopup->windowFlags().testFlag(Qt::NoDropShadowWindowHint));
        QVERIFY(purposePopup->windowFlags().testFlag(Qt::NoDropShadowWindowHint));
    }

    void themeLoads() // verifica se o recurso visual foi incorporado e os tokens foram resolvidos
    {
        const QString style = gui::theme::styleSheet();
        QVERIFY(!style.isEmpty());
        QVERIFY(!style.contains('@'));
    }
};

QTEST_MAIN(QtWindowTest)
#include "qt_window_test.moc"
