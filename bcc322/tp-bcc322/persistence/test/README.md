# Organização e critérios dos testes

Cada pasta possui um executável e uma responsabilidade. `shared/test_support.hpp`
não conhece SQLite; `sqlite_fixture.hpp` apenas monta o adaptador e cria um banco
temporário exclusivo. O fixture é destruído depois dos objetos que usam o banco.
Os casos de contrato recebem `PersistenceFactory&` e podem ser reaplicados a um
novo adaptador usando outra montagem em `main.cpp`.

## Rastreabilidade

| Grupo | Evidência |
| --- | --- |
| `unit/main.cpp` | Validações puras realmente utilizadas pela produção e serialização JUnit; nenhum driver no link |
| `contract/contract_cases.cpp` | Commit, rollback, aborto integral, operação repetida, versão, atomicidade entre produtos, metadados, paginação e inteiros |
| `integration/main.cpp` | Unicode e reabertura, snapshots, escritores concorrentes, falha por trigger entre saldo e histórico, threads, esquema e IDs |
| `functional/business_cases.cpp` | Fluxo entrada/saída/contagem, com política escolhida pelo consumidor |
| `acceptance/main.cpp` | Critérios PA-01 a PA-06 descritos abaixo |
| `dll/main.cpp` | Contratos e consumidores alternativos somente pela DLL; destruição no módulo criador |

Os testes usam verificações que lançam exceções, independentes de `NDEBUG`.
Nenhum teste depende da ordem de outro: cada cenário recebe banco e Factory novos.
O fluxo funcional integrado tem etapas sequenciais dentro de um único cenário.

## Verificação de diferentes lógicas de negócio

`shared/business_client.hpp` é um consumidor mínimo de teste que depende apenas
dos contratos. Políticas não são incorporadas ao repositório ou ao esquema.
Os mesmos cenários são executados diretamente e pela DLL, com a mesma implementação
de persistência e sem recompilar o adaptador para cada política.

| Mudança simulada | Política anterior | Política alternativa | Evidência exigida |
| --- | --- | --- | --- |
| Saldo mínimo | Preservar 10 unidades | Permitir consumo até zero | Mesma solicitação recusada e depois aceita; recusa não gera histórico |
| Autorização | Somente gestor | Gestor ou vendedor | Responsável autorizado é preservado; recusa não deixa movimento |
| Ajuste | Justificativa obrigatória | Contagem automática sem justificativa | Gravação aceita sem justificativa apenas após a troca de política |
| Precisão e classificação | Centésimos | Milésimos, unidade litro e movimento quality-sample | Valor 0,125 é recusado antes e aceito depois, sem enum fixo no driver |
| Teto de quantidade | Limite original da API | Limite comercial ampliado | Inteiro acima do limite original é armazenado exatamente |

O fluxo integrado verifica 40 → 100 → 88 → 84, versões e cadeia do histórico.
Esses testes demonstram compatibilidade com as mudanças enumeradas; não provam
compatibilidade universal com qualquer regra ou modelo de dados.

## Aceitação

- **PA-01:** outra unidade só observa a mudança depois do commit.
- **PA-02:** uma rejeição de negócio posterior cancela uma transferência já parcialmente preparada.
- **PA-03:** reenvio com a mesma operação preserva a decisão originalmente confirmada.
- **PA-04:** políticas incompatíveis com o contrato são rejeitadas sem gravações parciais.
- **PA-05:** trocar a política e reabrir o armazenamento preserva os dados históricos anteriores.
- **PA-06:** o consumidor pode decidir que contagem igual não exige escrita.

O alvo de aceitação também grava e lê saldo e histórico em processos separados.

## Limites identificados

Os testes PA-04 registram dois limites deliberados do contrato atual:

1. Saldo negativo não é representável. Uma regra de backorder baseada em saldo
   negativo exigirá revisão do contrato e da restrição do esquema, ou um novo
   modelo de pedidos pendentes separado do saldo físico.
2. A escala é de milésimos e os metadados aceitam até três casas. Uma quarta casa
   exige uma estratégia de escala diferente e migração dos dados existentes.

Além disso, o contrato atual é de estoque. Clientes, vendas ou outros agregados
exigem interfaces, mapeamentos e migrações próprios. Atomicidade entre diferentes
bancos/serviços não está coberta pela Unit of Work local.

O serviço de estoque de produção ainda não utiliza esta persistência. Os testes
com consumidores alternativos verificam a fronteira arquitetural; não substituem
os testes de integração que serão necessários ao conectar `StockService`.

## Relatórios e validação do runner

`shared/junit_report.hpp` serializa os resultados. O runner em `test_support.hpp`
registra tempos, preserva falhas e continua os casos seguintes. `GI_TEST_REPORT_DIR`
ativa os relatórios. A suíte identifica cada caso por nome único entre todos os
XMLs, inclusive quando um contrato é repetido pelo consumidor DLL.

`reporting/main.cpp` é um fixture de diagnóstico, não uma suíte do produto.
`reporting/verify_reports.py` confirma que os 52 resultados reais são XML válido e
verifica, em diretório temporário, falha comum, exceção desconhecida, continuidade
do runner, retorno zero em sucesso e retorno não zero se o relatório não puder
ser escrito. Casos artificiais nunca são enviados ao GitLab.
