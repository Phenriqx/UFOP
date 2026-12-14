# TP4 de Sistemas Operacionais — Mural de mensagens

O servidor guarda uma única mensagem em memória, com valor inicial `inicio`. Em um mesmo processo, o socket TCP consulta a mensagem, a API REST consulta e altera a mensagem, e o WebSocket notifica os clientes conectados a cada atualização via REST.

## Executar

Instale o SDK do .NET 10 e execute o comando abaixo na raiz do projeto.

```sh
dotnet run
```

As interfaces aceitam conexões locais. O TCP usa `127.0.0.1:9000` e o REST e o WebSocket usam `localhost:8080`. Encerre com Ctrl+C. A mensagem volta para `inicio` ao reiniciar o servidor.

## Demonstrar as três interfaces

1. Consulte o estado por HTTP. O retorno inicial é `{"mensagem":"inicio"}`.

   ```sh
   curl http://localhost:8080/mensagem
   ```

2. Abra uma conexão em `ws://localhost:8080/ws` no Postman ou em outro cliente WebSocket. Mantenha a conexão aberta.

3. Use o Postman para enviar `POST http://localhost:8080/mensagem` com `Content-Type: application/json` e o corpo abaixo. A resposta HTTP é `200` com o mesmo JSON. O cliente WebSocket recebe `Ola IPC` em texto puro assim que o servidor processa a atualização.

   ```json
   {"mensagem":"Ola IPC"}
   ```

4. Em outro terminal, conecte-se por TCP. Digite `GET` e pressione Enter. O servidor devolve `Ola IPC` terminada por uma quebra de linha. Um cliente TCP equivalente ao `nc` também funciona.

   ```sh
   nc 127.0.0.1 9000
   ```

5. Repita o `GET` HTTP do primeiro passo e confira que ele devolve `{"mensagem":"Ola IPC"}`.

O campo `mensagem` deve conter uma string sem `CR` ou `LF`, pois a quebra de linha delimita a resposta no TCP. Entradas inválidas retornam HTTP `400` e preservam a mensagem atual.

## Teste automatizado

Com uma instância recém-iniciada do servidor e o Node.js 22 ou posterior, execute o comando abaixo em outro terminal.

```sh
node tests/integracao.mjs
```

O teste confere o estado inicial, mantém dois clientes WebSocket conectados, publica duas atualizações por REST e verifica as notificações e as leituras por TCP e HTTP. Também verifica que o servidor rejeita uma mensagem com quebra de linha e preserva o estado. Reinicie o servidor antes de executar novamente.
