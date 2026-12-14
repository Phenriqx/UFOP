import assert from 'node:assert/strict';
import { once } from 'node:events';
import { createConnection } from 'node:net';

const urlRest = 'http://localhost:8080/mensagem';
const urlWebSocket = 'ws://localhost:8080/ws';
const limiteMs = 5000;

function pedirRest(opcoes) {
    return fetch(urlRest, { ...opcoes, signal: AbortSignal.timeout(limiteMs) });
}

async function lerRest() {
    const resposta = await pedirRest();
    assert.equal(resposta.status, 200);
    return resposta.json();
}

function publicar(texto) {
    return pedirRest({
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ mensagem: texto }),
    });
}

function lerTcp() {
    return new Promise((resolve, reject) => {
        const cliente = createConnection({ host: '127.0.0.1', port: 9000 });
        let resposta = '';
        cliente.setEncoding('utf8');
        cliente.setTimeout(limiteMs, () => cliente.destroy(new Error('Sem resposta TCP.')));
        cliente.once('connect', () => cliente.write('GET\n'));
        cliente.on('data', (trecho) => {
            resposta += trecho;
            if (resposta.includes('\n')) {
                cliente.destroy();
                resolve(resposta);
            }
        });
        cliente.once('end', () => reject(new Error('Conexão TCP encerrada antes da resposta completa.')));
        cliente.once('error', reject);
    });
}

function esperarEvento(socket, evento) {
    return once(socket, evento, { signal: AbortSignal.timeout(limiteMs) });
}

assert.deepEqual(await lerRest(), { mensagem: 'inicio' });
assert.equal(await lerTcp(), 'inicio\n');

const clientes = [new WebSocket(urlWebSocket), new WebSocket(urlWebSocket)];
try {
    await Promise.all(clientes.map((cliente) => esperarEvento(cliente, 'open')));

    for (const texto of ['Ola IPC', 'Olá, comunicação!']) {
        const notificacoes = clientes.map((cliente) => esperarEvento(cliente, 'message'));
        const [resposta, [primeiroEvento], [segundoEvento]] = await Promise.all([
            publicar(texto),
            ...notificacoes,
        ]);
        assert.equal(resposta.status, 200);
        assert.deepEqual(await resposta.json(), { mensagem: texto });
        assert.equal(primeiroEvento.data, texto);
        assert.equal(segundoEvento.data, texto);
        assert.deepEqual(await lerRest(), { mensagem: texto });
        assert.equal(await lerTcp(), `${texto}\n`);
    }

    const invalida = await publicar('uma\noutra');
    assert.equal(invalida.status, 400);
    assert.deepEqual(await lerRest(), { mensagem: 'Olá, comunicação!' });
    assert.equal(await lerTcp(), 'Olá, comunicação!\n');

    await Promise.all(clientes.map(async (cliente) => {
        const fechado = esperarEvento(cliente, 'close');
        cliente.close(1000);
        const [evento] = await fechado;
        assert.equal(evento.code, 1000);
    }));
    console.log('Teste integrado passou: REST, TCP e dois clientes WebSocket.');
} finally {
    for (const cliente of clientes) {
        cliente.close();
    }
}
