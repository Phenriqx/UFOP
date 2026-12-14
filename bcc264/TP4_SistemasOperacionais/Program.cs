using System.Net.WebSockets;
using System.Text;
using System.Threading.Channels;

var builder = WebApplication.CreateBuilder(args);
builder.WebHost.UseUrls("http://localhost:8080");
builder.Services.AddSingleton<Mural>();
builder.Services.AddHostedService<ServidorTcp>();

var app = builder.Build();
app.UseWebSockets();

app.MapGet("/mensagem", (Mural mural) => new Mensagem(mural.Ler()));

app.MapPost("/mensagem", (Mensagem entrada, Mural mural) =>
{
    if (entrada.Texto is not { } texto || texto.Contains('\n') || texto.Contains('\r'))
    {
        return Results.BadRequest(new { erro = "O campo mensagem deve conter um texto de uma linha." });
    }

    mural.Atualizar(texto);
    return Results.Ok(new Mensagem(texto));
});

app.MapGet("/ws", async (HttpContext contexto, Mural mural) =>
{
    if (!contexto.WebSockets.IsWebSocketRequest)
    {
        contexto.Response.StatusCode = StatusCodes.Status400BadRequest;
        return;
    }

    var inscricao = mural.Inscrever();
    using var cancelamento = CancellationTokenSource.CreateLinkedTokenSource(
        contexto.RequestAborted, app.Lifetime.ApplicationStopping);
    try
    {
        using var socket = await contexto.WebSockets.AcceptWebSocketAsync();
        var envio = EnviarAtualizacoes(socket, inscricao.Reader, cancelamento.Token);
        var recepcao = AguardarFechamento(socket, cancelamento.Token);

        await Task.WhenAny(envio, recepcao);
        cancelamento.Cancel();
        try
        {
            await Task.WhenAll(envio, recepcao);
        }
        catch (OperationCanceledException) when (cancelamento.IsCancellationRequested)
        {
        }

        if (socket.State == WebSocketState.CloseReceived)
        {
            await socket.CloseOutputAsync(WebSocketCloseStatus.NormalClosure, null,
                contexto.RequestAborted);
        }
    }
    catch (OperationCanceledException) when (cancelamento.IsCancellationRequested)
    {
    }
    catch (WebSocketException)
    {
        // Um cliente pode desconectar abruptamente durante a leitura ou o envio.
    }
    finally
    {
        mural.Desinscrever(inscricao);
    }
});

app.Run();

static async Task EnviarAtualizacoes(WebSocket socket, ChannelReader<string> mensagens,
    CancellationToken cancelamento)
{
    await foreach (var texto in mensagens.ReadAllAsync(cancelamento))
    {
        await socket.SendAsync(Encoding.UTF8.GetBytes(texto).AsMemory(),
            WebSocketMessageType.Text, endOfMessage: true, cancelamento);
    }
}

static async Task AguardarFechamento(WebSocket socket, CancellationToken cancelamento)
{
    var buffer = new byte[1024];
    while (true)
    {
        var resultado = await socket.ReceiveAsync(buffer.AsMemory(), cancelamento);
        if (resultado.MessageType == WebSocketMessageType.Close)
        {
            return;
        }
    }
}
