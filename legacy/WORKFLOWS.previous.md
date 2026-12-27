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

## Transformação vetorial do texto

1. Selecionar a camada de texto e clicar **Transform Text** (ou
   **Move, Rotate, Resize** no painel rápido).
2. Mover arrastando dentro da caixa; redimensionar pelas alças; girar
   arrastando logo fora de um canto. Shift mantém proporções ao
   redimensionar. Ctrl redimensiona a partir do centro; Alt/Ctrl
   ao girar encaixa em passos de 45 graus.
3. Usar **Edit Existing Text** para voltar à edição do mesmo texto,
   sem nova seleção quando somente esse objeto está selecionado.
4. Confirmar que mover, girar, escalar e desfazer/refazer são operações
   vetoriais e que texto, fonte, contorno e outras camadas permanecem
   editáveis. Salvar .kra, fechar e verificar após reabrir.
5. Repetir com texto rotacionado, múltiplos objetos na mesma camada,
   outros objetos vetoriais na camada, camada bloqueada e dois documentos.
   Sem seleção inequívoca, cancelar o seletor não deve alterar a obra.
6. Testar com mouse e mesa digitalizadora; testar alças com zoom e DPI alto.
   O modo de dimensões exatas continua nas opções nativas da ferramenta.

A escala segue as regras originais do Krita, incluindo suas particularidades
para texto em caminho ou contornos. Depois de entrar na ferramenta vetorial,
também é possível selecionar outras formas clicando nelas; o adaptador não
restringe o comportamento geral do Krita. Testes interativos no Windows
continuam pendentes.

## Painel contextual de camadas

- Criar camada vetorial vazia, inserir um texto (inclusive vazio), adicionar
  uma forma não textual e excluir texto/forma. O indicador deve alternar entre
  o ícone nativo, T (somente texto) e T+ (texto com outras formas).
- Testar texto agrupado, texto oculto e camada bloqueada. A identificação
  independe de visibilidade e bloqueio; a edição direta permanece restrita
  aos objetos editáveis diretamente selecionáveis. Agrupados exigem o fluxo
  vetorial nativo.
- Confirmar que miniaturas são as projeções reais das camadas, incluindo
  transparência e escala de DPI. Menu de configuração oferece tamanhos
  24, 40 e 64, além do controle deslizante original.
- Passar o cursor na camada: tooltip nativo com tipo, contagem, primeiro trecho
  de texto e miniatura. Verificar nomes/textos com HTML literal e caracteres
  Unicode. O trecho é limitado e escapado.
- Selecionar um texto: a faixa contextual exibe botões de editar/propriedades
  e transformar; editar abre Text Properties mesmo se estava oculto.
  Selecionar pintura ou várias camadas: a faixa desaparece.
- Salvar, reabrir, desfazer/refazer, duplicar e alternar documentos para
  verificar atualização do tipo. O conteúdo e o nome do documento permanecem
  intactos. Verificar painel estreito, máscaras, grupos e temas claro/escuro.

As miniaturas existentes são reaproveitadas; não há geração de imagens
substitutas nem reconhecimento de texto rasterizado. A validação visual e
funcional do aplicativo compilado ainda deve ser feita no Windows.


## Painel rápido de pincéis

- Abrir Brush Panel na barra rápida, selecionar por miniatura e conferir
  que o preset e o traço coincidem com o seletor original, inclusive
  pesquisa, categorias e modo detalhado. Fechar/abrir o painel.
- Marcar um preset pela estrela, entrar em Favorites, desmarcar, voltar
  a All e confirmar a alteração também no sistema nativo de tags. Reiniciar
  o editor e conferir persistência. Testar dois presets com mesmo nome e
  recurso não salvo; se a etiqueta estiver indisponível, não criar outra.
- Ajustar tamanho e opacidade nos dois painéis e com atalhos nativos;
  verificar 0%, 50%, 100%, valores fracionários em pixels e troca de
  presets. A opacidade segue o motor e a dinâmica do pincel.
- Clicar Brush, desenhar, clicar Eraser, apagar, retornar a Brush.
  Repetir cliques no mesmo modo, alternar pelo E e conferir indicadores.
  Testar a preferência de tamanho/opacidade independentes da borracha.
- Alternar janela, documento, camada bloqueada, camada vetorial e
  documento somente leitura; testar fechamento da última obra.
  Confirmar que não há mudanças em um documento inativo.
- Testar pressão da mesa digitalizadora e undo/redo do traço, tema claro/
  escuro, painel estreito, escala de DPI e presets de motores diferentes.

A borracha rápida é o modo de composição nativo E do pincel atual, não um
novo preset. A compilação e os testes interativos no Windows continuam
necessários.

## Seletor rápido de cores

- Abrir Color Panel, escolher uma cor no seletor e desenhar. Conferir
  a cor ativa na barra original e a mesma amostra no histórico nativo
  (o histórico registra cores usadas, não meramente escolhidas).
- Abrir History, selecionar cor antiga e testar modo global e por
  documento; alternar obras, janelas e fechar a última vista.
- Clicar + Favorite; deve criar/selecionar Studio Favorites, salvar a
  cor e abrir PaletteDocker. Repetir com outra cor e a mesma cor;
  confirmar que a repetição exata não cria segunda amostra.
- Abrir Favorites, selecionar uma cor, verificar cor original e
  perfil/precisão num documento não sRGB. Remover/editar amostras,
  desfazer/refazer e salvar com o docker original. Reiniciar o Krita,
  conferir persistência e exportar a paleta KPL pelo gerenciador nativo.
- Bloquear a paleta e tentar adicionar; remover a paleta e cancelar a
  substituição. Verificar que outra paleta não é sobrescrita, inclusive
  se tiver nome igual. Trocar de documento antes de confirmar diálogos.
- Clicar Color Picker, amostrar um pixel do canvas, testar configurações
  nativas de conta-gotas. Clicar Fill e preencher uma área delimitada,
  testar tolerância, referência de outras camadas e undo/redo.
- Conferir as ações originais, camada bloqueada, documento somente leitura,
  tema claro/escuro, dock estreito e pressão da mesa.

A validação de compilação e o teste da aplicação gráfica continuam
pendentes. As alterações não implementam outro seletor, formato de
paleta, motor de preenchimento ou algoritmo de conta-gotas.

## Seleção e transformação de área

- Abrir Quick selection. Criar seleções por retângulo, elipse, laço,
  varinha, polígono e cor semelhante. Comparar as regiões com a ferramenta
  original e testar parâmetros de tolerância.
- Abrir Tool Options e alternar substituir, adicionar, subtrair e
  intersectar; testar a seleção de pixels e vetorial. O modo escolhido
  permanece no sistema original de opções de cada ferramenta.
- Selecionar tudo, inverter, limpar e restaurar; testar exibir/ocultar,
  aumentar, reduzir e feather. Cancelar os diálogos e conferir undo/redo.
- Ativar/desativar Selection Actions Bar e conferir a barra contextual
  nativa quando uma seleção estiver ativa.
- Em uma camada de pintura editável, selecionar uma região e acionar
  Transform Selection. Mover, girar, redimensionar, confirmar e desfazer.
  O botão não deve habilitar sem pixels selecionados, em camada bloqueada,
  com várias camadas selecionadas ou documento somente leitura.
- Trocar documento/camada e remover seleção; verificar atualização de
  disponibilidade e que Transform geral continua acessível separadamente.
- Salvar/reabrir .kra, testar zoom, DPI, temas, painel estreito e atalhos
  originais. Homologação interativa no Windows ainda necessária.

## Filtros e efeitos rápidos

- Abrir Studio > Filters and effects, escolher desfoque gaussiano,
  nitidez, HSV, balanço de cor, dessaturação e inversão. Verificar que
  efeitos instantâneos também abrem diálogo quando acionados pelo Studio,
  enquanto menus originais conservam comportamento.
- Ajustar raio, saturação/valor e demais controles próprios; alternar
  Preview. Com intensidade 0%, conferir pixels originais e ausência
  de stroke/auto-keyframe; com 100%, comparar exatamente ao filtro nativo.
- Testar 25/50/75% com pixels RGB opacos e transparentes, seleção vazia,
  seleção retangular e bordas suaves. O resultado deve misturar pixels
  filtrados e originais, não simplesmente mudar raio ou saturação.
- Mover slider rapidamente e clicar OK antes da atualização visual;
  confirmar o último valor, desfazer/refazer, repetir último filtro e
  reabrir ajustes. Cancelar deve restaurar pixels originais.
- Alternar obras, camada bloqueada/somente leitura e mudança de camada
  durante preview; confirmar que nenhuma outra obra sofre alterações.
- Verificar máscara de filtro a 100%, botão indisponível em intensidade
  parcial, filtros multiframe e LOD em obras grandes. Comparar perfis
  de cor e imagens HDR. A prévia depende do tempo de processamento
  do filtro e do hardware.
- Rodar o teste nativo testFilterIntensityCopy no alvo kis_painter_test
  quando BUILD_TESTING estiver habilitado. A CI de desenvolvimento atual
  usa validações estáticas/Qt isoladas e compila o editor sem a suíte
  completa de testes nativos; homologação gráfica ainda pendente.

## Aparência de camada

- Em duas camadas de pintura com formas sobrepostas, alternar Normal,
  Multiply, Screen, Add, Overlay, Darken, Lighten, Soft/Hard Light e
  Difference; comparar ao seletor All original. Escolher modo incomum
  no seletor completo e retornar ao compacto sem alterar o modo.
- Testar RGB/CMYK/HDR e grupos pass-through; somente os modos válidos
  para o espaço de composição devem aparecer, sem fallback silencioso.
- Alterar opacidade pelo slider e menu 0/25/50/75/100%; testar undo/redo,
  seleção rápida de outra camada, exclusão e troca de documento durante
  o ajuste. Nenhuma edição deve atingir outra camada ou obra.
- Ativar Alpha lock em camada parcialmente transparente; pintar e apagar,
  verificando a restrição de alfa nativa. Desativar e conferir o estado.
- Criar Clip group sobre uma forma, pintar na nova camada e verificar
  que Clip limita pelo alfa combinado das camadas inferiores do grupo.
  Alternar Clip e desfazer/refazer; testar seleção de camadas irmãs.
- Conferir botões em máscaras, grupos, camadas vetoriais, múltipla seleção,
  camadas bloqueadas e documento somente leitura. Salvar/reabrir .kra e
  verificar modos, opacidade, recorte e bloqueio. Homologação gráfica no
  Windows continua necessária; os contratos estáticos verificam integração.

## Interface contextual

- Abrir duas obras e alternar pincel, borracha, formas, preenchimento,
  gradiente, conta-gotas, seleções, movimento, transformação, texto,
  seleção vetorial, ferramenta de assistentes e uma ferramenta de plugin.
  Conferir os controles visíveis e os menus nativos ainda disponíveis.
- No pincel, alterar tamanho e opacidade pela faixa, pelo painel de
  presets e pela barra original; os valores devem acompanhar o mesmo
  provider. Testar E e as preferências de tamanho/opacidade da borracha.
  Trocar aba, janela, ferramenta ou camada durante um arraste e confirmar
  que um valor antigo não chega à nova obra. Testar camada bloqueada,
  máscara não editável, documento somente leitura, teclado e mesa.
- Em seleção, testar os comandos rápidos e a guarda de Transform Selection.
  Em Move, alternar para Transform; no Transform, experimentar Free e
  Perspective e abrir os modos avançados em Tool Options.
- Em texto/vetor, abrir Text Properties, editar texto existente e
  transformar. Testar seleção de formas sem texto e camada bloqueada.
- Testar Tool Options na configuração docker e popup. Abrir/fechar ou
  reorganizar os dockers pela interface nativa; a faixa não deve fechar
  painéis por conta própria. Reabrir Quick selection pelo menu de barras
  de ferramentas, mudar workspace e testar restauração do layout.
- Fechar a última obra e confirmar que os comandos contextuais somem;
  abrir outra e conferir atualização. Repetir em duas janelas, temas,
  DPI elevado, tela estreita e com atalhos nativos.
- Rodar os testes estáticos e test_studio_context na CI Qt. A compilação
  integral e o teste visual no Windows ainda são necessários.
