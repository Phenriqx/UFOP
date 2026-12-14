using System.Text.Json.Serialization;
using System.Threading.Channels;

internal sealed record Mensagem([property: JsonPropertyName("mensagem")] string? Texto);

internal sealed class Mural
{
    private readonly object _controle = new();
    private readonly HashSet<Channel<string>> _inscricoes = [];
    private string _mensagem = "inicio";

    public string Ler()
    {
        lock (_controle)
        {
            return _mensagem;
        }
    }

    public void Atualizar(string mensagem)
    {
        lock (_controle)
        {
            _mensagem = mensagem;
            foreach (var inscricao in _inscricoes)
            {
                inscricao.Writer.TryWrite(mensagem);
            }
        }
    }

    public Channel<string> Inscrever()
    {
        var inscricao = Channel.CreateUnbounded<string>(new UnboundedChannelOptions
        {
            SingleReader = true,
            SingleWriter = true,
        });
        lock (_controle)
        {
            _inscricoes.Add(inscricao);
        }

        return inscricao;
    }

    public void Desinscrever(Channel<string> inscricao)
    {
        lock (_controle)
        {
            _inscricoes.Remove(inscricao);
            inscricao.Writer.TryComplete();
        }
    }
}
