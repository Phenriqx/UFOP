# Repasse às equipes de negócio e GUI: integração do estoque persistente

> Entregue **este arquivo inteiro** às equipes e às IAs que trabalham nas outras
> camadas. Ele descreve o estado observado na branch `camadaDePersistencia`
> atualizada até `a9fa1e4` de `develop`. Confirmem novamente o commit-base antes
> de editar, pois as branches podem avançar. Leiam `AGENTS.md`, `gui/AGENTS.md`
> quando aplicável e a especificação vigente da API antes de mudar contratos.

## Objetivo e fronteiras

Queremos que o estoque da aplicação Qt sobreviva ao encerramento do processo,
sem colocar SQL ou regras RF01 na GUI e sem colocar Qt ou políticas comerciais na
DLL de persistência. A direção desejada é:

```text
GUI Qt -> InventoryController -> StockService -> serviço persistente
                                             -> PersistenceFactory / UnitOfWork
                                             -> adaptador SQLite (DLL)
```

O `main` da aplicação é o ponto de composição: cria a fábrica SQLite, o serviço
e a janela, e mantém os objetos vivos na ordem necessária. A janela chama o
contrato `StockService`; não chama SQLite. Não é necessário um carregador de
plugins ou outra interface gráfica.

## Estado observado

- `gui/main_qt.cpp` chama `createDemoStock()` e passa `registerDemoProduct` e
  `demoMovementHistory` à janela. A GUI atual usa somente estoque em memória.
- `gui/demo_stock.cpp` faz `dynamic_cast<InMemoryStockService&>` nos callbacks de
  cadastro e histórico. Eles falharão se receberem outro `StockService`.
- `gui/main_window.cpp::resetExample()` cria outro serviço e chama
  `quoteDialog_->stockReset()`. Esse fluxo é próprio da demonstração.
- `gui/gestao_gui.pro` vincula `gestao.dll`, mas não a DLL de persistência.
- `persistence/` já fornece `PersistenceFactory`, `UnitOfWork`, `StockRepository`,
  `operationId`, versão, transação e DLL SQLite. Não há ligação operacional com
  `StockService`.
- `QuoteController` guarda clientes, preços e rascunhos em memória. Persistir
  estoque não torna esses dados persistentes.

## Decisões que as equipes devem registrar juntas

1. **Regras RF01 únicas:** a implementação persistente precisa usar a mesma
   validação, precisão em milésimos, busca Unicode, autorização, regras de saída
   e precedência de erros da implementação em memória. Não copiar todo o
   algoritmo para outro serviço. Escolher a menor extração ou porta de
   armazenamento que permita compartilhar a política.
2. **Identificadores:** hoje o serviço em memória devolve `MOV-n` por instância;
   o banco atribui um ID persistente e exige `operationId` único. Definir como
   o serviço persistente gera a chave de reenvio, qual ID apresenta ao usuário,
   e como recupera a decisão após um commit de resultado desconhecido. Preservar
   o contrato público existente até decisão explícita baseada na especificação.
3. **Catálogo:** decidir como cadastrar produto com saldo inicial zero e como
   abrir um banco existente sem reinicializar saldos ou histórico. Saldo inicial
   positivo precisa de política de auditoria explícita.
4. **Conflitos:** uma escrita só tem sucesso depois de `commit()`. Após conflito
   de versão ou snapshot, descartar a unidade; uma nova tentativa deve refazer
   autorização e regras sobre um novo estado conforme política definida. Não
   repetir uma operação após commit incerto sem consultar `operationId`.
5. **Leituras:** consulta por nome deve conservar a semântica Unicode e percorrer
   todas as páginas necessárias. Definir a autorização, o alcance e a paginação
   do histórico e dos indicadores antes de expô-los fora da demonstração.

## Pedido à equipe de lógica de negócio

- Tornar reutilizáveis as regras RF01 ou permitir armazenamento injetado no
  serviço de negócio. Escolher a menor mudança que preserve assinaturas,
  respostas e ordem das validações da API pública. O serviço não deve importar
  `sqlite3.h`, `gui/` nem conhecer caminhos de banco.
- Especificar a propriedade e o tempo de vida do serviço, fábrica e callbacks
  nas fronteiras das DLLs. Objetos criados por uma DLL devem ser destruídos pelo
  módulo correto.
- Criar casos de contrato executáveis para memória e persistência com as mesmas
  entradas: 56 cenários RF01, autorização, precisão, Unicode, regra de saída,
  `NO_CHANGE`, reabertura, conflito e falhas técnicas. Não mudar silenciosamente
  resultados existentes para fazer o novo backend passar.
- Entregar à equipe de integração a API mínima acordada e os testes. A equipe
  de integração implementará o adaptador persistente sem duplicar a política.

## Pedido à equipe de GUI

- Manter `InventoryController` e a janela dependentes de `StockService`, sem
  incluir SQLite. Substituir ou generalizar somente os callbacks de cadastro e
  histórico que hoje exigem `InMemoryStockService`. Se uma capacidade não estiver
  disponível, a janela deve apresentá-la como indisponível, sem `dynamic_cast`.
- Separar a composição de demonstração da composição persistente. No modo
  persistente, abrir a aplicação não pode recriar o catálogo nem apagar dados.
  Definir comportamento explícito para o botão **Reiniciar exemplo**; ele não
  deve apagar banco ou limpar orçamentos por acidente.
- Preservar a regra de feedback: confirmar sucesso de escrita somente após
  `commit()`; se falhar a consulta posterior, informar que a escrita foi
  confirmada mas a atualização da tela falhou. Em commit incerto, orientar
  consulta antes de repetir a operação.
- Testar cadastro, histórico, indicadores, abertura e fechamento da janela,
  reinício da aplicação e tratamento de erros com um serviço persistente de
  teste. Manter os testes Qt e do controlador existentes.
- Tratar persistência de orçamentos como tarefa separada; os dados de
  `QuoteController` continuam em memória até existir um contrato próprio.

## Entregas da equipe de integração e persistência

- Implementar o serviço persistente após a definição da API de regras comuns.
  Usar uma `UnitOfWork` curta por operação e retornar sucesso somente após
  commit. Manter SQLite privado à DLL de persistência.
- Montar um executável integrado que vincule as DLLs usando o mesmo toolchain
  MSYS2 UCRT64 para GUI, negócio, integração e persistência. A composição pode
  ficar fora da GUI; os contratos acordados devem permitir a injeção limpa.
- Testar arquivo reaberto em outro processo, atomicidade de saldo e histórico,
  reenvios, concorrência e destruição de objetos nas fronteiras das DLLs.
- Alterar contratos ou esquema de `persistence/` apenas quando um caso de uso
  e um teste demonstrarem que os contratos atuais são insuficientes.

## Ordem de trabalho e aceite conjunto

1. Registrar as cinco decisões acima com exemplos de entradas e saídas.
2. Executar casos de contrato compartilhados para a implementação atual.
3. Equipe de negócio disponibiliza as regras comuns; integração implementa o
   serviço persistente sobre `UnitOfWork`.
4. Equipe da GUI injeta capacidades de cadastro e histórico e define o modo
   persistente, mantendo a janela independente de SQLite.
5. Integrar o ponto de entrada e o build; executar testes de DLL, RF01, Qt,
   durabilidade, concorrência e reabertura com o mesmo UCRT64.

**Aceite final:** uma entrada confirmada aparece na GUI, permanece após fechar
e reabrir a aplicação, tem um único movimento no histórico e não é duplicada
por reenvio. Rejeição ou falha antes do commit não muda saldo nem histórico.
O modo demonstrativo e os 56 cenários existentes continuam funcionando.

As equipes devem informar arquivos modificados, decisões de contrato, testes
executados e limitações reais. Até o ponto de entrada usar o serviço persistente,
não declarar que a aplicação já está integrada ao banco.
