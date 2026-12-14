# Orientações para agentes — GestaoInteligente (BCC322)

Este repositório implementa, em C++17, a API de estoque RF01 do projeto acadêmico GestaoInteligente. Priorize correção, simplicidade, alta coesão, baixo acoplamento, legibilidade e manutenção. A menor mudança correta é preferível a uma reestruturação ampla.

## Fonte de verdade e escopo

- A especificação vigente da API é a fonte de verdade para requisitos, operações, códigos de retorno, validações e casos de uso. O `README.md` e `ARCHITECTURE_DECISIONS.md` dão contexto, mas não substituem essa especificação. Não invente requisitos nem afirme conformidade com uma versão de PDF indisponível.
- As quatro operações principais de estoque são `recordReceipt`, `recordWithdrawal`, `adjustInventory` e `query`. Preserve regras R01–R10, assinaturas, contratos públicos e estados observáveis, a menos que a tarefa peça expressamente uma mudança aprovada.
- A base atual já possui GUI desktop Qt 6, Factory para serviço em memória e módulo SQLite independente. Não introduza outra stack de frontend, integração HTTP, autenticação ou acoplamento GUI–SQLite sem pedido e contrato explícitos.
- Edite o `README.md` somente quando a tarefa pedir ou quando a mudança tornar incorreta uma informação que ele já apresenta. Nesse caso, atualize apenas o trecho afetado.
- Não modifique `Makefile`, `.gitlab-ci.yml`, configurações de build ou contratos públicos quando a tarefa não envolver esses arquivos. Se precisar mudar algum deles, explique a necessidade e o risco antes.

## Estrutura atual

- `include/estoque/`: tipos e contratos públicos da API.
- `src/`: implementação em memória, validação e aplicação demonstrativa.
- `test/unit/`, `test/functional/`, `test/acceptance/`: testes da API e 56 cenários de aceitação.
- `gui/`, `test/gui/`: interface Qt 6 Widgets, controlador desacoplado de Qt, QSS e testes de lógica/widgets. O executável demonstrativo usa estoque em memória.
- `persistence/`: contratos próprios, SQLite, Factory, Unit of Work, repositório e suítes de persistência.
- `integration/`: composição do executável Qt persistente, adaptação de `StockService` ao repositório e testes. A GUI recebe o serviço e as capacidades de cadastro e histórico por injeção.
- `ARCHITECTURE_DECISIONS.md`: decisões de arquitetura, mantidas em português.
- `README.md` e comentários técnicos/Doxygen: inglês. Não traduza identificadores ou mensagens contratuais sem necessidade.

## Estilo de código

- Leia a skill `.agents/skills/codigo-claro/SKILL.md` ao escrever, revisar ou refatorar código.
- Use nomes expressivos e **tipos C++ explícitos**; neste repositório, não introduza `auto`.
- Para padronizar a escrita C++, utilize `.clang-format` (quatro espaços, chaves em blocos de controle e estilo consistente). O formatador não substitui a revisão de nomes, contratos e responsabilidades.
- Preserve integralmente os comentários e contratos Doxygen (`/** ... */` e `///`); ajustes de indentação não devem alterar seu conteúdo.
- Preserve `const`, referências, categorias de valor, precisão decimal e ordem das verificações.
- Não crie abstrações, classes, heranças, templates ou camadas sem benefício concreto. Evite duplicação sem fragmentar funções simples.
- Quantidades são validadas nas entradas e tratadas internamente em milésimos inteiros. Não troque por acumulação em `double` nem adicione tolerâncias arbitrárias a comparações inteiras.
- Preserve a atomicidade de saldo, histórico e identificadores e a política de sincronização envolvendo callbacks e mutex.
- Comente o motivo de decisões não óbvias; não escreva comentários que apenas repitam o código.

## Frontend (somente quando houver tarefa de interface)

- Leia também `.agents/skills/frontend-design/SKILL.md` para Qt Widgets, `.ui`, QSS, Signals & Slots, acessibilidade e revisão visual.
- Consulte `gui/AGENTS.md`. O shadcn/ui é referência visual de componentes e temas; a implementação existente usa Qt, não React, Tailwind ou API HTTP.
- O texto da interface pode estar em português do Brasil, de acordo com o público da aplicação; mantenha identificadores e documentação técnica consistentes com o projeto.

## Validação e entrega

- Antes de alterar, confira o estado do Git e leia somente os arquivos pertinentes. Preserve alterações locais de outras pessoas.
- Para mudanças em C++, use os alvos existentes conforme o risco: `make test`, `make run_dll_tests`, `make run_dll`. Para frontend: `make run_gui_logic_test` e, com Qt instalado, `make run_gui_qt_test`; para persistência: `make test_persistence`.
- Os cenários CT-01 a CT-56 devem continuar passando; testes adicionais devem verificar casos novos sem modificar os contratos silenciosamente.
- Diferencie testes executados de testes não executados. Linux/WSL não comprova funcionamento Windows nativo nem a execução remota da pipeline.
- Revise `git diff --check`, nomes de arquivos alterados e efeitos colaterais; informe o que mudou, por quê, testes executados e pendências.
- Não execute `git reset --hard`, `git clean`, `push --force` nem exclua branches sem solicitação explícita. Evite misturar alterações de fim de linha (LF/CRLF) com refatorações.
