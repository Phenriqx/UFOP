# Diretrizes da interface gráfica

- Usar Qt 6 Widgets e C++17; editar o layout em `.ui` quando possível.
- Conectar eventos com Signals & Slots tipados; manter o controlador independente de Qt.
- Consumir o contrato público StockService e a biblioteca dinâmica; não duplicar regras de negócio.
- Injetar dependências e manter a criação do serviço separada do controlador.
- Inspirar-se no shadcn/ui: tokens semânticos no tema, componentes consistentes, feedback textual, foco visível e hierarquia clara.
- Priorizar funções pequenas, nomes em inglês, comentários curtos em português sem acentuação na declaração e chaves no padrão existente.
- Não adicionar React, Tailwind, servidor ou dependências sem necessidade.
- Não alterar arquivos da lógica de negócio, persistência ou pipeline sem alinhamento com a equipe.
- Testar controlador, widgets e vinculação dinâmica antes de integrar mudanças.
