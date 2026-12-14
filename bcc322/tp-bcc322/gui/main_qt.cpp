#include "main_window.hpp"
#include "demo_stock.hpp"
#include "theme.hpp"

#include <QApplication>

int main(int argc, char* argv[]) // inicia o Qt e fornece a fabrica de estoque para a janela
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("GestaoInteligente"));
    app.setStyle(QStringLiteral("Fusion"));
    app.setStyleSheet(gui::theme::styleSheet());
    gui::MainWindow window(gui::createDemoStock, nullptr, gui::registerDemoProduct,
                           gui::demoMovementHistory);
    window.show();
    return app.exec();
}
