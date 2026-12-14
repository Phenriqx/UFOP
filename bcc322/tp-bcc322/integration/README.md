# Integração do estoque persistente

O executável `gestao_persistent_gui` compõe a GUI Qt, a DLL de negócio e a DLL
SQLite. A GUI depende apenas de `StockService` e de callbacks de cadastro e
consulta de movimentações. O modo de demonstração continua disponível em
`gestao_gui`.

`PersistentStockService` usa as decisões compartilhadas em `stock_rules.hpp`.
O serviço verifica a autorização e o código antes de abrir a unidade de trabalho.
Cada movimentação avalia apenas o produto encontrado, com o saldo em milésimos.
A versão e o `operationId` pertencem à integração. O sucesso com ID `MOV-n`
depende da confirmação da transação. Conflitos são reavaliados sobre um estado
novo. O SQLite grava o marcador de confirmação na mesma transação que o saldo e
o movimento. Se a confirmação ficar incerta, reenviar os mesmos dados com o
mesmo usuário recupera a movimentação original, inclusive após reabrir o banco.
Se a transação tiver sido revertida, o serviço reavalia a operação sobre o saldo
vigente. O marcador é removido após a confirmação e uma solicitação idêntica
posterior volta a ser uma nova operação. Se falhar a remoção do marcador, o
resultado confirmado ainda é informado e uma reabertura pode recuperá-lo uma
vez. A API RF01 não recebe uma chave do chamador para distinguir reenvios de
novas solicitações idênticas enquanto houver um marcador ou para recuperar uma
confirmação já concluída.

No Windows, use o mesmo MSYS2 UCRT64 para todas as DLLs e o Qt:

```powershell
$env:Path = 'C:\msys64\ucrt64\bin;C:\Windows\system32;C:\Windows'
mingw32-make run_persistent_stock_test
mingw32-make run_persistent_gui_test
mingw32-make build_persistent_gui
.\bin\gestao_persistent_gui.exe
```

Para executar as demais suítes, use `mingw32-make test-all`. Os testes usam
bancos temporários e não alteram o banco da aplicação.

O banco é criado na pasta de dados da aplicação determinada pelo Qt. Não há
carga inicial automática: cadastre os produtos pela interface, com saldo zero,
e registre entradas auditadas. O botão de reinício da demonstração fica oculto
no executável persistente. Os itens, preços e clientes do orçamento continuam em
memória. O SQLite guarda o número do orçamento, a data da solicitação, a versão
e a data de emissão do PDF, e o primeiro envio confirmado.

Em **Orçamentos → Envios e indicador**, consulte pelo número para registrar
manualmente o envio de um PDF emitido, inclusive depois de reabrir a aplicação.
Informe o período de solicitação e a data de corte para obter a média entre a
solicitação e o primeiro envio, com os totais de enviados e pendentes.

Na janela persistente, selecione **Ver histórico** e consulte pelo código do
produto. A tabela mostra os movimentos confirmados em ordem de registro, com
páginas de até 20 itens. A consulta usa a permissão de leitura do estoque.

Em **Contagem física**, abra a sessão do mês e consulte pelo código ou pelo
próximo produto pendente. Registre a quantidade encontrada mesmo quando ela
coincidir com o saldo. A sessão conserva os produtos previstos na abertura e
exibe acurácia, cobertura e itens sem contagem. Use **Recontar** para substituir
uma conferência antes de encerrar a sessão.

Se o saldo mudar durante a conferência, consulte o produto novamente antes de
registrar a quantidade. Use **Ajustar** no estoque para corrigir divergências.
O saldo usado na conferência permanece registrado. O responsável pela
contagem usa o perfil simulado de estoquista do aplicativo.

## Limites atuais

A consulta por nome aplica o filtro RF01 a cada página do mesmo snapshot e
mantém apenas os resultados encontrados. Os indicadores da GUI persistente
usam contagens por tipo calculadas no SQLite. O histórico completo continua
disponível para consumidores que precisam dos registros.
Os callbacks de cadastro, histórico e indicadores são montados junto com a
fábrica de cada executável e esperam o tipo de serviço criado por ela. Preserve
o mesmo toolchain e runtime de C++ e recompile os consumidores ao alterar as DLLs.
O PDF continua no local escolhido pelo vendedor. A consulta de um orçamento de
outra sessão recupera os dados de envio do PDF emitido.
