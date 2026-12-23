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
   criar uma camada vetorial e inserir texto. Selecionar a camada vetorial novamente, usar Studio > Editable text >
   Edit Existing Text e clicar no objeto textual para editar conteúdo, fonte e
   alinhamento pela ferramenta nativa; salvar .kra, fechar,
   reabrir e editar o mesmo conteúdo. Conferir desfazer/refazer. Não rasterizar.
5. Criar uma camada, duplicá-la, bloquear alfa, agrupá-la e testar recorte.
   A herança alfa do Krita é própria de sua arquitetura de grupos.
6. Aplicar filtro com pré-visualização, cancelar, reaplicar e exportar PNG;
   reabrir .kra para garantir preservação das camadas.
7. Testar menu Studio, atalhos e barra com janela pequena, DPI elevado e
   tema claro/escuro.

O adaptador já oferece comandos de inserção/reedição no menu Studio.
A próxima etapa é expor esse fluxo no próprio painel de camadas e testar
a persistência e edição dos objetos no Windows.
