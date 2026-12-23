# Primeira fase: fluxos reais de desenho

A interface de estúdio usa as mesmas ações registradas por KisMainWindow,
KisViewManager e KoToolFactoryBase. Nenhuma segunda implementação do canvas,
motor de traço, composição ou arquivo deve ser introduzida para esse fim.

| Operação | Ação / mecanismo nativo | Estado |
| --- | --- | --- |
| Pincel | KritaShape/KisToolBrush | Mapeado; teste com mesa pendente |
| Borracha | erase_action (modo E) | Mapeado; não é um motor independente |
| Balde e amostragem | KisToolFill / KisToolColorSampler | Mapeados |
| Degradê | KritaFill/KisToolGradient | Mapeado |
| Seleção livre / contígua | KisToolSelectOutline / KisToolSelectContiguous | Mapeadas |
| Transformação | KisToolTransform | Mapeada |
| Camadas e grupo | KisNodeManager | Mapeados via ações |
| Bloqueio alfa e grupo de recorte | toggle_layer_alpha_lock / create_quick_clipping_group | Mapeados; semântica de recorte do Krita |
| Texto editável | SvgTextTool / KisShapeLayer | Mapeado; não há ainda uma categoria exclusiva de camada de texto |
| Filtros | filter_gallery | Mapeado |
| Salvar, exportar | .kra original / file_export_file | Motor original |

## Critérios de homologação no Windows

1. Abrir e criar documentos usando os menus nativos. Pintar em duas camadas
   com a mesa digitalizadora e confirmar variação de pressão e histórico.
2. Usar a barra Quick drawing para alternar pincel, modo borracha, balde e
   conta-gotas. Conferir desativação de comandos incompatíveis.
3. Selecionar por laço e varinha, transformar e desfazer. Confirmar que a
   ação não altera camadas não selecionadas.
4. **Texto**: abrir uma obra, criar um texto pela ferramenta de texto ou
   criar uma camada vetorial e inserir texto. Selecionar a camada vetorial novamente e usar o botão de texto no
   painel de camadas (também disponível no menu contextual ou Studio).
   Com um objeto, deve entrar na edição direta; com vários, escolher a
   prévia correta. Editar conteúdo, fonte e alinhamento pela ferramenta nativa; salvar .kra, fechar,
   reabrir e editar o mesmo conteúdo. Conferir desfazer/refazer. Não rasterizar.
5. Criar uma camada, duplicá-la, bloquear alfa, agrupá-la e testar recorte.
   A herança alfa do Krita é própria de sua arquitetura de grupos.
6. Aplicar filtro com pré-visualização, cancelar, reaplicar e exportar PNG;
   reabrir .kra para garantir preservação das camadas.
7. Testar menu Studio, atalhos e barra com janela pequena, DPI elevado e
   tema claro/escuro.

## Cenários adicionais do painel de camadas

- Camada de pintura, camada vetorial sem texto e vários nós selecionados:
  botão desabilitado; nenhum texto novo deve ser criado.
- Camada com texto bloqueada, oculta ou pertencente a documento somente
  leitura: botão desabilitado.
- Camada com dois textos: escolher o segundo, editar e verificar que o
  primeiro permanece inalterado. Cancelar a escolha não deve mudar a obra.
- Alternar entre duas obras e verificar se o botão acompanha a nova camada.
- Desfazer a exclusão de um objeto de texto, selecionar sua camada e editar
  novamente. Testar texto aninhado separadamente pelo fluxo nativo.
- Clicar com botão direito em uma camada que não é a única ativa: o menu
  jamais deve editar a camada ativa anterior.

Os cenários acima ainda precisam ser homologados em uma aplicação
compilada, com arquivos .kra reais.

## Formatação rápida de texto

Ao selecionar um texto editável com a ferramenta de texto, o docker Text
Properties abre no modo rápido. Fonte, tamanho e alinhamento reutilizam os
controles QML nativos. Cor e contorno usam o modelo de propriedade SVG, com
diálogos Qt de cor/largura e comandos de edição do Krita. Sem seleção de
caracteres, aplica ao objeto; com trecho selecionado, fonte, tamanho, cor e
contorno aplicam ao trecho. Alinhamento usa o modelo de parágrafo.

- Conferir que fonte principal muda sem remover fontes de fallback, tamanho
  mantém a unidade, e alinhamento não altera a obra ao apenas abrir o painel.
- Escolher preenchimento e contorno RGBA; modificar a largura em pontos;
  remover o contorno; cancelar os diálogos sem editar o documento.
- Conferir undo/redo de cada operação e round-trip de .kra.
- Em estilos mistos, a largura não pode ser ajustada até escolher um contorno
  uniforme. Cor explícita converte o preenchimento/contorno selecionado em
  cor sólida; não altera outros objetos.
- Alternar entre duas obras e duas camadas; bloquear camada e alternar
  ferramenta. Controles rápidos devem ser desabilitados fora de texto editável.
- O botão de modo avançado mantém as abas Paragraph, Character e Preset.
- Testar painel estreito, tema claro/escuro e seleção parcial de texto.

A aplicação e verificações estáticas do patch não substituem a homologação
interativa da interface e das propriedades SVG no Windows.
