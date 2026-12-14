# Camada de persistência

Implementação C++17 separada da API de estoque existente. Fornece contratos de
repositório, uma unidade de trabalho explícita e uma Factory; o primeiro adaptador
é SQLite, distribuído também como DLL/biblioteca compartilhada.

## Dependências e organização

```text
consumidor --> contracts.hpp <-- adaptador SQLite
composição --> sqlite_factory.hpp --> Factory --> UnitOfWork --> StockRepository
```

- `include/gestao/persistence/contracts.hpp`: tipos de transporte, erros e interfaces.
- `include/gestao/persistence/sqlite_factory.hpp`: configuração e criação do adaptador.
- `src/sqlite_persistence.cpp`: conexão, statements RAII, esquema, migração e implementação.
- `src/validation.hpp`: validações estruturais puras, compartilhadas pelo adaptador e pelos testes unitários.
- `test/`: suítes independentes em `unit`, `contract`, `integration`, `functional`, `acceptance` e `dll`; fixtures em `shared`.
- `vendor/sqlite/`: SQLite oficial, fixado e compilado como C, sem download no build.
- `build.mk`: alvos incluídos pelo Makefile raiz.

O contrato não inclui SQLite, SQL, tipos de apresentação, autenticação ou políticas
comerciais. Não depende de `InMemoryStockService` nem dos seus containers privados.
Os tipos próprios em milésimos evitam persistir `double` ou formatos de interface.

## Utilização

```cpp
#include "gestao/persistence/sqlite_factory.hpp"

namespace gp = gestao::persistence;

auto factory = gp::createSqliteFactory({"dados/estoque.sqlite", 1000});
auto work = factory->createUnitOfWork();
work->stock().add({"cimento", "Cimento CP-II", "saco", 0, 40000, 0});
work->commit();
```

O diretório pai deve existir. A biblioteca usa caminhos UTF-8. A aplicação recebe
`PersistenceFactory&` por injeção; somente a composição conhece a função concreta.

## Contrato transacional

Cada UnitOfWork abre uma conexão e uma transação própria. Todos os seus repositórios
participam dessa transação. Não há detecção automática de objetos modificados:
as operações de escrita são explícitas. `commit()` confirma tudo; `rollback()` e
destruição sem confirmação desfazem tudo. Unidades encerradas não podem ser reutilizadas.

Uma falha em qualquer escrita aborta a unidade inteira, inclusive alterações
anteriores. Saldo e histórico só podem mudar juntos por `recordChange()`. O retorno
da escrita é provisório até o commit. Cadastros iniciais e alterações de metadados
não criam movimentações de estoque. `updateMetadata()` ignora os campos `balance`
e `version` do objeto recebido e usa apenas `expectedVersion` para controlar a atualização.

Cada unidade pertence à thread criadora; repositórios são referências emprestadas,
nunca devem ser destruídos pelo consumidor. Uma Factory pode criar unidades em
threads diferentes e pode ser destruída antes delas. A destruição dos handles
invoca `destroy()` na implementação, liberando o objeto na DLL de origem.
Snapshots e resultados não expõem os objetos internos do adaptador.

## Concorrência e reenvios

- SQLite usa WAL, foreign keys, statements preparados e sincronização FULL.
- Leituras dentro da mesma unidade observam um snapshot consistente.
- Atualizações verificam a versão esperada e incrementam a versão de forma atômica.
- Versão desatualizada, snapshot que não pode virar escritor ou contenção acima do
  timeout resultam em `ConflictError`; o chamador deve criar uma nova unidade.
- Não há repetição automática de callbacks ou operações.
- `operationId` é único em todo o banco. Reenvio não é tratado como novo sucesso:
  a restrição rejeita duplicações e `findOperation()` permite recuperar o original.
  O chamador deve comparar o conteúdo antes de considerar um reenvio equivalente.
- IDs de movimento são persistentes e ordenados; lacunas são permitidas.
- Erro técnico de commit que não permite classificar o resultado produz
  `CommitOutcomeUnknownError`; consultar a operação antes de decidir reenviar.

O rollback é tentado após falhas e na destruição, sem exceções no destrutor.
Isso não promete recuperar hardware defeituoso ou determinar todo resultado de
falha de energia; a durabilidade depende também do sistema de arquivos/dispositivo.

## Integridade e evolução

O repositório preserva integridade estrutural: chave única, referências, saldos
não negativos, versões e histórico somente de acréscimo pela interface. Não valida
permissões, tipos de movimentação, formato de código, teto comercial, referência
fiscal ou semântica da contagem. Essas regras pertencem ao serviço de negócio.

O esquema é identificado por `application_id`. A versão 2 adiciona marcadores
de movimentações pendentes de confirmação e um índice para a contagem por tipo.
O adaptador migra bancos da versão 1 em uma transação, preservando saldos e
movimentações. Bancos de outro aplicativo, bancos não vazios sem versão e
versões futuras são recusados. O SQL fica privado em `migrate()` no adaptador.
Recompile os consumidores da DLL para usar o contrato atualizado do repositório.

A infraestrutura é extensível a outros agregados, mas não serializa qualquer
objeto automaticamente: um novo agregado precisa de contrato, mapeamento,
migração e testes. Evitamos CRUD genérico que permita apagar histórico ou burlar
invariantes. Repositórios futuros podem compartilhar a conexão privada da unidade.

## Build e testes

Na raiz, com GCC e GNU Make:

```sh
make test_persistence        # todas as seis suites e durabilidade entre processos
make run_persistence_unit   # validações puras, sem SQLite
make run_persistence_contract
make run_persistence_integration
make run_persistence_functional
make run_persistence_acceptance
make run_persistence_dll
make build_persistence_dll  # somente biblioteca
make test                   # inclui suites existentes e persistência
```

No Windows, substituir `make` por `mingw32-make`. Artefatos ficam em `bin/`:
`gestao_persistence.dll` + import library, ou `libgestao_persistence.so` no Linux.
O consumidor da DLL é compilado sem `persistence/src/`, com import/export explícito.
Somente a suíte de integração inclui o driver para preparar esquemas e injetar
falhas reais. O consumidor DLL não vincula objetos SQLite nem fontes do adaptador.

| Suíte | Casos | Responsabilidade |
| --- | ---: | --- |
| Unitários | 8 | Configuração, paginação, metadados, versões, estrutura e propriedade, sem banco |
| Contrato | 9 | Garantias públicas, com Factory injetada e fixture novo a cada caso |
| Integração | 7 | SQLite real: reabertura, snapshots, contenção, triggers, esquema e IDs |
| Funcionais | 6 | Fluxo completo e cinco variações de regras de negócio |
| Aceitação | 6 | Critérios PA-01 a PA-06, incluindo limites explícitos de evolução |
| DLL | 16 | Nove contratos, seis fluxos e propriedade dos objetos através da fronteira binária |

São 52 execuções de casos, incluindo repetições intencionais pela DLL. Dois processos
adicionais verificam que saldo e histórico sobrevivem ao encerramento do gravador.
Os 16 casos anteriores foram preservados: nove em contrato e sete em integração.
O runner informa o nome do caso que falhou e calcula a contagem a partir dos casos reais.

A rastreabilidade e a avaliação das mudanças de negócio estão em
[`test/README.md`](test/README.md). Os consumidores alternativos são apenas fixtures:
não representam uma nova implementação de `StockService` de produção.

As suítes não simulam falha de energia, disco cheio ou commit ambíguo; essas situações
exigem infraestrutura de injeção de falhas específica. Linux está previsto no build
para execução no CI; os resultados locais devem informar a plataforma usada.

## Relatórios JUnit no GitLab

O job `persistence_tests` configura `GI_TEST_REPORT_DIR=bin/test-results`. O runner
escreve um XML por suíte, com nome, classe, arquivo de origem, tempo e detalhes das
falhas. Os casos repetidos pela DLL têm nomes distintos para não serem descartados
pelo GitLab. O runner continua os casos da suíte após uma falha e retorna status
não zero quando houver falhas, erros ou impossibilidade de gravar o relatório.

O pipeline publica `bin/test-results/*.xml` como `artifacts:reports:junit`, com
`when: always` e retenção de 14 dias. Os testes de negócio continuam em outro job;
seu runner atual ainda não gera JUnit. Os modos de durabilidade entre processos
continuam sendo verificados pelo status de saída e pelos logs.

Para gerar e validar os relatórios localmente no PowerShell:

```powershell
$env:GI_TEST_REPORT_DIR = 'bin/test-results'
mingw32-make test_persistence build_persistence_report_fixture
python persistence/test/reporting/verify_reports.py
```

O verificador usa apenas a biblioteca padrão do Python 3. Ele analisa os seis XMLs,
confere contagens, nomes únicos, arquivos e tempos e executa um fixture isolado com
falhas intencionais. Esses resultados artificiais ficam em uma pasta temporária e
não entram nos artefatos reais. Sem `GI_TEST_REPORT_DIR`, os testes funcionam apenas
com a saída de console, sem exigir Python.

## Fronteira binária e escopo

A interface é C++: biblioteca e consumidor devem usar compilador, arquitetura,
runtime e ABI compatíveis. Mudanças em interfaces ou layouts públicos exigem
recompilar os consumidores. A DLL deve permanecer carregada até a destruição dos
objetos e resultados relacionados. Apenas a criação é exportada; demais chamadas
usam interfaces virtuais. Não há carregador de plugins nem singleton global.

A integração de `StockService` com estes contratos não faz parte desta entrega:
o demonstrador e o serviço em memória existentes continuam funcionando como antes.
Assim, implementar a persistência não altera silenciosamente o comportamento da API.
