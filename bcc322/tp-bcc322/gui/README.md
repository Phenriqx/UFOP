# Interface gráfica — GestãoInteligente (RF01)

A GUI utiliza C++17 e Qt 6 Widgets (6.4 ou superior), seguindo os slides
**Desenvolva GUI com Qt**: formulário visual, layouts, qmake, Signals & Slots
e processamento do metaobjeto pelo moc. O `.ui` pode ser editado no Qt Designer.
A aparência usa os princípios do shadcn/ui de forma abstrata (tokens semânticos,
componentes consistentes, formulários e feedback), sem React, Tailwind ou navegador.

## Instalação no VS Code (PowerShell)

Use o mesmo MSYS2 UCRT64 e MinGW-w64 para o Qt, a API e a GUI. Se necessário,
atualize o MSYS2 primeiro (repita a atualização se ela solicitar reinício):

```powershell
& "C:\msys64\usr\bin\bash.exe" -lc "pacman -Syu"
& "C:\msys64\usr\bin\bash.exe" -lc "pacman -S --needed mingw-w64-ucrt-x86_64-qt6-base mingw-w64-ucrt-x86_64-qt6-tools"
$env:Path = "C:\msys64\ucrt64\bin;$env:Path"
qmake6 -v
```

`qt6-base` fornece Qt Widgets, Qt Test e qmake6. `qt6-tools` permite usar o
Designer. Não misture a instalação UCRT64 com Qt para MSVC ou outro MinGW.

Na raiz do projeto:

```powershell
mingw32-make clean_gui
mingw32-make run_gui
```

A primeira execução compila `gestao.dll`, gera o Makefile da GUI com qmake,
processa `main_window.ui` com uic e `main_window.hpp` com moc, e vincula
`bin/gestao_gui.exe` à DLL existente. Os artefatos ficam em `bin/`.
Para confirmar a dependência:

```powershell
objdump -p bin/gestao_gui.exe | Select-String "DLL Name: gestao.dll"
```

No Linux, instale as ferramentas e cabeçalhos de desenvolvimento do Qt 6.4+
e execute `make run_gui`. O executável usa `libgestao.so` na mesma pasta.
Se qmake6 tiver outro nome, informe `make run_gui QMAKE=/caminho/para/qmake`.

## Como utilizar

1. A tela abre consultando `cimento-cp2` com 40 sacos.
2. Registrar entrada: quantidade 60, referência `NF 1523`. Saldo 100.
3. Registrar saída: quantidade 12, referência `pedido 884`, finalidade Pedido. Saldo 88.
4. Ajustar inventário: contagem 84, justificativa `contagem do deposito`. Saldo 84.
5. Consultar pelo código ou pelo nome (código vazio para buscar só pelo nome).
6. Tentar retirar 100 sacos: operação recusada. Consultar novamente: saldo 84.
7. Reiniciar exemplo: restaura o cenário inicial com 40 sacos.

Para cadastrar um produto, escolha **Cadastrar produto** e informe código, nome
e unidade de medida. A consulta exibe o produto com saldo zero após a confirmação.
Use **Registrar entrada** para a primeira movimentação. O cadastro dura até
reiniciar a demonstração ou fechar o aplicativo.

A tabela exibe exclusivamente os resultados devolvidos pelo controlador; se
não houver resultados ou a atualização falhar, não exibe um saldo antigo como
se fosse atual. Dois cliques ou Enter em uma linha selecionada copiam o código ao formulário.
Os perfis exibidos correspondem a identidades simuladas, não a autenticação.

Em **Orçamentos**, adicione itens e selecione **Simular estoque**. A tabela
mostra solicitado, saldo disponível, projeção e situação por item. Produtos
ausentes e falhas de consulta ficam sem saldo exibido. A simulação vale para o
momento da consulta, sem reservar mercadoria ou alterar o orçamento. Repita a
simulação para obter os saldos atuais.

## Organização

- `main_qt.cpp`: inicializa QApplication, tema e injeta a fábrica na janela.
- `main_window.ui`: formulário e layouts editáveis no Qt Designer.
- `main_window.hpp/.cpp`: janela, eventos Qt e atualização de componentes.
- `theme.hpp`, `theme.qss`, `resources.qrc`: tokens e estilo Qt centralizados.
- `assets/gestao-mark.png`, `assets/chevron-down.png`: marca e seta incorporadas pelo `resources.qrc`, sem caminhos externos.
- `gestao_gui.pro`: configuração do qmake (moc, uic, rcc e biblioteca dinâmica).
- `inventory_controller.hpp/.cpp`: adapta formulários ao `StockService` sem depender de Qt.
- `demo_stock.hpp/.cpp`: fábrica do cenário em memória e cadastro no catálogo da demonstração.
- `test/gui/main.cpp`: testes existentes do controlador, sem dependência de Qt.
- `test/gui/qt_window_test.cpp`: testes dos widgets, sinais e fluxo da janela.

O clique de `QPushButton` emite `clicked`, ligado ao slot `executeAction`.
O slot coleta dados e invoca o controlador; emite `feedbackChanged` para o slot
`showFeedback`, que apresenta o retorno. As conexões são tipadas, por ponteiros
para membros. `Q_OBJECT` é processado pelo moc. O Qt cuida do loop de eventos;
não há Win32 nem callbacks de `WindowProcedure`.

## Testes

```powershell
mingw32-make run_gui_logic_test
mingw32-make run_gui_qt_test
mingw32-make run_dll_tests
mingw32-make run
```

O teste Qt roda com `-platform offscreen`, sem abrir uma janela interativa.
Ele verifica sinais, campos condicionais, movimentações, rejeição, consulta,
reinicialização, ativação por mouse/teclado, precisão em kg e geometria dos
formulários. O formulário permite rolagem quando a janela não comporta todos
os controles; a rolagem não deve surgir sem necessidade na janela padrão.
Os testes Qt são executados em um job separado na pipeline, com Qt 6 instalado;
`mingw32-make test` mantém os testes anteriores. `clean_gui` remove os artefatos
Qt sem apagar fontes. Para editar o formulário, abra `gui/main_window.ui` no
Qt Designer do mesmo ambiente UCRT64.

## Limites atuais

A janela possui o serviço e injeta `StockService&` no controlador. A fábrica é
recebida no construtor da janela e fornece um novo serviço ao reiniciar o exemplo.
Mudanças internas da API que preservem o contrato não exigem reescrever o formulário.
Mudanças no contrato ou ABI exigem adaptar o controlador e recompilar a DLL e a GUI.
O estoque segue em memória; não existe autenticação real ou ligação ao SQLite.
Não use a função de reinício com uma fábrica de produção/persistente sem adaptar
explicitamente seu comportamento.
