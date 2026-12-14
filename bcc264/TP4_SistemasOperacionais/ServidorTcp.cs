using System.Net;
using System.Net.Sockets;
using System.Text;

internal sealed class ServidorTcp(Mural mural) : BackgroundService
{
    protected override async Task ExecuteAsync(CancellationToken encerramento)
    {
        var servidor = new TcpListener(IPAddress.Loopback, 9000);
        servidor.Start();
        try
        {
            while (!encerramento.IsCancellationRequested)
            {
                var cliente = await servidor.AcceptTcpClientAsync(encerramento);
                _ = Atender(cliente, encerramento);
            }
        }
        catch (OperationCanceledException) when (encerramento.IsCancellationRequested)
        {
        }
        finally
        {
            servidor.Stop();
        }
    }

    private async Task Atender(TcpClient cliente, CancellationToken encerramento)
    {
        using (cliente)
        {
            try
            {
                using var stream = cliente.GetStream();
                using var leitor = new StreamReader(stream, Encoding.UTF8, leaveOpen: true);
                using var escritor = new StreamWriter(stream, new UTF8Encoding(false), leaveOpen: true)
                {
                    NewLine = "\n",
                    AutoFlush = true,
                };

                while (await leitor.ReadLineAsync(encerramento) is { } comando)
                {
                    var resposta = comando == "GET" ? mural.Ler() : "ERRO: use GET";
                    await escritor.WriteLineAsync(resposta.AsMemory(), encerramento);
                }
            }
            catch (OperationCanceledException) when (encerramento.IsCancellationRequested)
            {
            }
            catch (IOException)
            {
                // A conexão pode cair enquanto o cliente está sendo atendido.
            }
        }
    }
}
