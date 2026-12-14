# Decisões de arquitetura — GestãoInteligente (Sprint 3)

Este documento registra as decisões adotadas na implementação da API RF01 (estoque). Não cria requisitos novos e não substitui o contrato `GestaoInteligente_API_V3.pdf.pdf`.

## 1. Organização e responsabilidades

| Arquivo / módulo | Responsabilidade |
| --- | --- |
| `include/estoque/types.hpp` | Tipos, dados, resultados e situações do contrato público. |
| `include/estoque/contracts.hpp` | Interfaces `Query<T,F>`, `Rule<T>` e `StockService`. |
| `include/estoque/stock_factory.hpp` e `src/stock_factory.cpp` | Criação e destruição do serviço em memória pela biblioteca e montagem do catálogo inicial. |
| `include/estoque/collection.hpp` | Coleção de transporte, sem expor o armazenamento do serviço. |
| `src/in_memory_stock_service.cpp` | Orquestração do estoque em memória, sincronização, histórico e identificadores locais. |
| `include/estoque/stock_rules.hpp` e `src/stock_rules.cpp` | Decisões RF01 usadas pelos serviços em memória e persistente. |
| `src/stock_validation.cpp` | Validação de códigos, quantidades, textos e data/hora UTC. |
| `test/shared/test_support.hpp` | `TestFixture` de teste e função `check`, sem casos de aceitação. |
| `test/acceptance/scenarios.cpp` | Implementação dos CT-01 a CT-56. |
| `test/unit/` e `test/functional/` | Testes unitários e três etapas do fluxo funcional. |
| `gui/main_window.ui`, `gui/main_window.cpp` e `gui/theme.*` | Apresentação Qt, eventos, formulários e aparência. |
| `gui/inventory_controller.cpp` | Adaptação da entrada da GUI ao contrato `StockService`, sem dependências de Qt. |
| `persistence/` | Persistência SQLite com contratos, Repository, Factory e Unit of Work independentes da GUI. |
| `integration/` | Serviço de estoque persistente e ponto de composição da aplicação Qt com as duas DLLs. |

Mantemos contratos em `include/` e implementações em `src/`. A aplicação fornece o catálogo inicial e a política de autorização à fábrica. A fábrica monta `InMemoryStockService` e devolve um ponteiro para `StockService` que delega sua destruição à biblioteca.

## 2. Forma canônica das classes

- **Tipos de dados (`Product`, `StockPosition`, `ReceiptData`, `AdjustmentData` e resultados):** utilizam membros que administram seus próprios recursos. Não precisam de cópia, atribuição ou destrutor escritos manualmente.
- **`WithdrawalData`:** possui construtor próprio para exigir a finalidade da operação. As demais operações especiais continuam sob responsabilidade do compilador.
- **`Collection<T>`:** contém um `std::vector<T>`; cópia, atribuição, movimentação e destruição seguem a **regra do zero**, sem gerenciamento manual de memória.
- **`Query<T,F>`, `Rule<T>` e `StockService`:** têm destrutores virtuais para destruição segura por referência/ponteiro da interface.
- **`InMemoryStockService`** delega as operações a um corpo privado definido no arquivo de implementação. O corpo reúne catálogo, histórico, regras, callbacks e mutex. Cada serviço cria seu próprio corpo e continua com cópia e movimentação proibidas. O auxiliar interno `detail::Handle<T>` compartilha o corpo por contagem de referências e o destrói ao liberar a última referência. A mudança de layout exige recompilar os consumidores que usam a classe concreta junto com a DLL.

A forma canônica não exige repetir operações especiais em todas as classes quando o compilador já produz o comportamento correto.

O teste unitário `testHandleBody`, em `test/unit/unit_tests.cpp`, verifica que uma alteração feita pela cópia do handle é visível pelo original. Ao atribuir outro corpo a um handle, o teste confere a destruição do corpo substituído, exercita a autoatribuição e verifica que o corpo compartilhado continua acessível até o último handle sair de escopo. Ao final, os dois corpos criados foram destruídos uma vez cada. O alvo `run_unit` executa esse teste.

## 3. Coesão, acoplamento e preservação do escopo

- As validações comuns ficam centralizadas; entrada, saída, ajuste e consulta mantêm seus contratos públicos.
- As quantidades são apresentadas como `double` na API, mas calculadas internamente em milésimos inteiros para evitar acúmulo de erro.
- Saldo, histórico e identificadores de movimentação são protegidos por `std::mutex`. Falhas de negócio não alteram o estoque.
- A permissão e o relógio UTC são fornecidos por dependências externas. Regras de saída são executadas fora do bloqueio do estoque, seguidas de nova verificação do saldo.
- `WithdrawalRuleGroup` agrupa regras opcionais de saída (Composite), sem acrescentar operações obrigatórias ao contrato RF01. A avaliação utiliza um snapshot para não executar callbacks sob o mutex.
- Os 56 cenários de aceitação são mantidos, com a mensagem final baseada na quantidade real de casos; permanece a exigência explícita de 56 casos para proteger a rastreabilidade.

## 4. Pendência P4 — portabilidade e independência dos testes funcionais

**Status: validação parcial em Windows nativo.** A equipe compilou e executou testes da janela com Qt 6 no Windows, incluindo a ligação à DLL do serviço. Isso não substitui a execução e o registro dos testes completos da API, DLL e Unicode nesse ambiente. A última alteração de rolagem também permanece sem nova validação Qt registrada.

### Verificações propostas para Windows

1. Usar um terminal Windows **fora do WSL**, com MinGW-w64/G++ e GNU Make (`mingw32-make`) compatíveis com C++17.
2. Verificar toolchain com `g++ --version` e `mingw32-make --version`.
3. Executar, nesta ordem, `mingw32-make clean`, `mingw32-make test`, `mingw32-make run_dll_tests` e `mingw32-make run_dll`.
4. Conferir a geração de `bin/gestao.dll`, `bin/libgestao.dll.a` e os executáveis em `bin/`, bem como a localização da DLL durante a execução.
5. Conferir especialmente os testes de Unicode (acentos, diferença entre maiúsculas/minúsculas, texto inválido e caracteres de quatro bytes), o formato UTC e os resultados dos 56 cenários, comparando-os com os resultados no Linux.
6. Registrar versão do compilador, comandos executados e resultados; se houver divergência, corrigir apenas a diferença real, sem alterar a API preventivamente.

**Outra decisão pendente:** as três funções em `test/functional/` são etapas de **um mesmo fluxo integrado**, com um único `TestFixture` (40 → 100 → 88 → 84). Elas não são três testes independentes. Confirmar se o professor exige independência; em caso positivo, criar cenários independentes mantendo também o fluxo integrado, evitando perder cobertura ou duplicar testes sem motivo.

A independência dos testes funcionais e a portabilidade completa não foram alteradas nesta limpeza: exigem decisão sobre os critérios da disciplina ou execução na plataforma-alvo.

## 5. Revisão de aderência à API V3

O contrato de referência continua sendo `output/pdf/GestaoInteligente_API_V3.pdf.pdf`. As correções abaixo não alteram `ReceiptData`, `WithdrawalData`, `AdjustmentData`, retornos ou interfaces públicas.

| Achado | Regra da API | Decisão |
| --- | --- | --- |
| Arredondamento de quantidades grandes | R04 | Reconverter o valor quantizado para `double` e rejeitar quando ele for diferente da entrada. Testar sacos inteiros e kg com até três casas também próximo de `MAX_QUANTITY`. |
| Referência fixa `inventario` em ajustes | R06 e R10 | Manter nesta Sprint: `AdjustmentData` não recebe identificador de conferência. O `id` da movimentação distingue cada ajuste, mas não identifica a conferência de origem. Uma referência própria exigiria revisar o contrato e os testes. |
| `Query<T,F>` e `Rule<T>` | Seção 4 e UML | Preservar como extensões opcionais documentadas; não transformar em pré-requisitos das quatro operações obrigatórias. |
| Relógio injetado pode retornar texto inválido | R09 e R10 | Antes de gravar, exigir `AAAA-MM-DDTHH:MM:SSZ`, com data e hora válidas. Retorno inválido é falha técnica (`std::runtime_error`), sem mudança de saldo, histórico ou próximo identificador. |

**Limite do relógio injetado:** o formato válido não comprova, sozinho, que o horário tenha sido obtido em UTC; a implementação fornecida por quem injeta o relógio ainda precisa respeitar essa origem. O relógio padrão usa `gmtime`.

**Limite do `double`:** a API não recebe texto decimal original. A verificação de ida e volta impede arredondamentos indevidos de valores distintos representáveis como `double`, mas não consegue recuperar casas decimais perdidas antes da chamada. Precisão decimal exata na fronteira exigiria uma alteração contratual (texto decimal ou inteiro escalado), que não faz parte desta Sprint.

**Pendências de validação:** faltam evidências registradas da suíte completa de DLL e Unicode no Windows nativo e da execução Qt após o último ajuste de rolagem. A equipe informou a correção de problemas anteriores na pipeline; ainda assim, os testes locais não comprovam o resultado do CI desta branch.


## 6. GUI Qt — escopo e validação da refatoração

- A mesma janela Qt recebe o serviço em memória na demonstração e o serviço SQLite no executável persistente. A composição vive nos pontos de entrada e a identidade de acesso é simulada nos dois modos.
- `MainWindow` controla widgets e feedback; `InventoryController` converte dados e chama `StockService`. Nenhum deles deve redefinir regras de negócio nem acessar o adaptador SQLite.
- O cadastro de produtos é uma extensão da demonstração: o controlador recebe uma função de cadastro opcional, sem ampliar `StockService` nem conectar a GUI ao SQLite.
- O formulário usa layouts Qt e uma área de rolagem quando falta altura. A interação pela tabela pode ocorrer por duplo clique ou teclado. Os testes Qt verificam estados, operações, ativação de células e geometria.
- Os testes da API, persistência, biblioteca compartilhada e controlador foram aprovados no Linux/WSL após a correção de sobreposição. Segundo a equipe, os testes Qt passaram no Windows antes do ajuste final de rolagem. A versão consolidada ainda precisa de uma última execução de `run_gui_qt_test` e inspeção visual antes do merge.

A skill `codigo-claro` orienta o código novo e alterado; a `frontend-design` orienta a interface Qt. Ambas priorizam mudanças pequenas, sem novas camadas ou padrões quando a arquitetura existente já atende às responsabilidades.
