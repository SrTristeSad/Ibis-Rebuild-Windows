# Camada de adaptação da interface

A interface Studio usa identificadores próprios, sem alterar os
identificadores nem os atalhos originais do Krita.

```
Studio (XMLGUI, toolbar, futuros painéis)
    -> comando studio_* (QAction de apresentação)
    -> KisStudioCommandBinding (contexto e encaminhamento)
    -> ação nativa do Krita
    -> canvas, histórico, camadas e arquivos .kra originais
```

`KisStudioActionAdapter` registra 48 comandos em cada janela, depois
do registro das ações nativas e antes de construir o XMLGUI.
`KisStudioCommandBinding` é o ponto comum de encaminhamento: só executa
se a ação nativa estiver disponível, habilitada e o contexto permitir.
O ícone e o estado marcado acompanham a ação nativa, inclusive quando
ela é acionada por atalho ou pelo menu original. Caso a ação seja
destruída ou ausente, a apresentação fica desativada. Não há estado
independente de pintura nem novo atalho concorrente.

O adaptador atualiza os contextos quando a vista, a camada, o conteúdo
dos nós ou a opção de leitura/escrita do documento mudam. Revalida
também antes de encaminhar cada clique. Recursos especiais como o
seletor de configurações de pincéis continuam usando os widgets nativos,
sem tentar reproduzi-los por uma QAction simples.

## Texto

- **Text**: ativa SvgTextTool. O clique no canvas usa a lógica nativa de
  inserção, inclusive a criação de camada vetorial quando necessária.
- **Edit Existing Text**: disponível para uma única camada vetorial selecionada e editável de
  documento gravável que contenha texto editável. O painel de camadas
  oferece um botão com a mesma ação e uma opção no menu contextual.
  Quando já há um texto selecionado, ele é mantido. Caso contrário,
  um único objeto é selecionado diretamente ou uma lista com prévias
  permite escolher entre vários objetos. A operação
  ativa SvgTextTool, seleciona o objeto e devolve o foco ao canvas.
  Não adiciona uma camada nem rasteriza o texto.
- **Transform Text**: usa o mesmo seletor de objeto, porém ativa
  InteractionTool (seleção vetorial). O Krita desenha as alças e usa
  ShapeMoveStrategy, ShapeResizeStrategy e ShapeRotateStrategy e os
  respectivos comandos de undo. O botão de edição retorna ao texto
  selecionado. A barra rápida, o painel de camadas, o menu contextual
  e o painel de formatação rápida oferecem a troca de modo.
- **New Vector Layer**: solicita a criação de camada vetorial pelo comando
  original, que administra a operação e o histórico.

Uma camada vetorial pode conter formas que não sejam texto. A ação
desabilita quando não há texto diretamente selecionável, quando há várias
camadas selecionadas ou quando o contexto é somente leitura, invisível ou
bloqueado. Textos dentro de grupos de formas aninhados ainda exigem a
navegação vetorial nativa; o Krita promove a seleção dos filhos de grupos
para o grupo, portanto o adaptador não tenta forçar essa seleção.

A lista de escolha pode processar eventos da interface: a camada,
o documento e a pertinência do objeto escolhido são revalidados antes
e depois da mudança de ferramenta, evitando operar sobre outra camada.

## Verificação

- Contrato estático: IDs únicos, destinos declarados upstream, treze ações
  rápidas, XML e hash CMake coerentes, integração no build e menus originais.
- Teste Qt isolado: disparo único, estado compartilhado entre dois aliases,
  disponibilidade, destruição da ação nativa e mudança de contexto antes
  de clicar, despacho personalizado e cancelamento sem disparar a ação nativa.
- O build integral no Windows e a homologação da aplicação gráfica são
  necessários para afirmar funcionamento completo no editor.

### Formatação rápida do texto

O docker nativo TextProperties recebe um modo inicial compacto; o modo avançado
continua disponível. Os controles existentes FontFamily, FontSize e TextAlign
são reaproveitados. Preenchimento e contorno passam por
KoSvgTextPropertyData/KoSvgTextPropertiesModel e KisTextPropertiesManager,
sem modificar pixels ou criar uma segunda pilha de undo. Escolher uma cor tem
semântica de cor sólida; largura copia o contorno existente em vez de mutá-lo
em lugar. Os diálogos validam novamente a obra, objeto e propriedades após
fechar, e cancelar não aplica alterações.

### Identificação de texto no painel de camadas

KisNodeModel usa dois novos papéis de apresentação antes de ReservedRole:
StudioTextLayerInfoRole (contagens de textos, textos diretamente selecionáveis
e formas) e StudioTextPreviewRole (primeiro trecho não vazio). A identificação
percorre KoSvgTextShape e KoShapeGroup, sem interpretar nomes, PNGs ou alterar
o tipo de camada. O delegado usa T/T+ no espaço do ícone de tipo de camada,
mantendo o cache e desenho nativos de miniaturas. KoShapeManager notifica
alterações estruturais mesmo sem pixels; o modelo reusa seu compressor de
atualização e desconecta os sinais ao trocar de documento. As ações mantêm
a validação individual do objeto e a faixa contextual não aparece para uma
seleção sem texto. A edição traz o docker Text Properties à frente.


### Seleção rápida de pincéis

O comando studio_brush_panel encaminha para toggleViewAction do docker
PresetDocker existente. O seletor mantém miniaturas, pesquisa e etiquetas.
Os botões All/Favorites alteram a própria seleção da etiqueta; a estrela
marca/desmarca o preset atual por ID no KisTagResourceModel, com a etiqueta
nativa ★ My Favorites. Se a etiqueta estiver indisponível, os controles
correspondentes ficam desabilitados; não há banco de favoritos paralelo.

Os controles de tamanho e opacidade usam KisDoubleSliderSpinBox e
KisCanvasResourceProvider (pixels e opacidade normalizada de 0 a 1).
A seleção continua via KisPaintopBox::resourceSelected. Pincel e Borracha
ativam a ferramenta nativa de pincel e acionam erase_action apenas se o
modo precisar mudar. As preferências de tamanho/opacidade independentes
da borracha permanecem sob controle do Krita. O painel observa a troca de
preset, recursos do canvas, mudança de ferramenta e documento, e não
edita uma camada bloqueada ou documento somente leitura. A sincronização
bloqueia sinais dos controles para não reenviar as alterações.

### Seleção rápida de cores

studio_color_panel alterna a visibilidade do docker ColorSelectorNg.
O seletor, as cores comuns e o histórico nativos são preservados. History
abre o popup KisColorHistory (cores efetivamente usadas, com o escopo
global/por documento configurado pelo usuário). Color Picker e Fill usam
as ações Studio já vinculadas às ferramentas nativas de amostragem e
preenchimento. O usuário continua escolhendo opções de preenchimento
nativas e clicando no canvas; o botão não preenche a obra automaticamente.

Favorites abre PaletteDocker e seleciona uma paleta KPL global criada no
primeiro uso por KisResourceModel. + Favorite adiciona a cor de primeiro
plano (KoColor, preserva perfil e precisão) pelo KisPaletteModel e salva
a versão com KisPaletteEditor. A configuração guarda apenas o ID do
recurso e um prefixo único de arquivo para reconhecer a paleta; não guarda
as cores. A paleta pode ser editada, removida, exportada e usada no sistema
original de paletas. Cores KoColor exatamente iguais não são repetidas;
paletas bloqueadas não são alteradas. A substituição de uma paleta
indisponível exige confirmação. A mudança de canvas é revalidada após
diálogos/seleção de paleta e o histórico desconecta o provider anterior.

### Seleção rápida

A barra Quick selection usa os mesmos QAction de retângulo, elipse, laço,
varinha mágica, selecionar tudo, inverter e deselecionar. Tool Options
encaminha para o docker compartilhado do Krita (modo e combinação de
seleção, parâmetros de tolerância etc.). Selection Actions Bar liga ou
desliga a barra contextual original do Krita por enable_sap. O menu Studio
mantém acesso aos filtros nativos de seleção (grow/shrink/feather), seleção
poligonal e por cores semelhantes, reselect e exibição da seleção.

Transform Selection só despacha KisToolTransform quando a camada de pintura
ativa é única, editável, o documento é gravável e o SelectionManager
confirma pixels selecionados. currentSelectionChanged atualiza o estado
do comando; a guarda também é verificada no clique. A ferramenta nativa
continua responsável por alças, movimento, escala, rotação, confirmação,
cancelamento e desfazer. Se a seleção mudar depois da ativação, vale o
comportamento normal da ferramenta nativa. Transform geral permanece
disponível para outros tipos de camada e outras operações.

### Filtros e intensidade

O menu Filters and effects abre seis filtros registrados no motor original
(gaussian blur, sharpen, hsvadjustment, colorbalance, desaturate e invert).
KisFilterManager::showStudioFilterDialog força o diálogo nativo mesmo
para efeitos originalmente instantâneos; os comandos originais preservam
seu comportamento. A galeria e os controles próprios de cada filtro
continuam acessíveis. O diálogo acrescenta KisSliderSpinBox de 0–100%.

O compressor de atualizações nativo agenda a prévia. Cada alteração
cancela a stroke anterior e aplica o filtro sobre pixels originais no
mesmo documento. A intensidade acompanha KisFilterStrokeStrategy e seus
clones LOD; KisPainter::copyAreaWithOpacity usa COMPOSITE_COPY, seleção e
opacidade nativos. Em 100%, chama o caminho copyAreaOptimized existente.
Em 0%, a prévia é cancelada e não é iniciado um novo stroke. O estado
previewDirty garante que confirmar antes da prévia atualizar use os
parâmetros mais recentes. O gerenciador registra imagem e nó da stroke
para cancelar/confirmar corretamente; mudanças de vista fecham o diálogo.

A intensidade fica separada da configuração de cada filtro, acompanha
Repeat/Adjust Last Filter durante a sessão e não é gravada em presets
nativos. Mask e Multiframe continuam nativos; criar máscara só é
habilitado a 100%, porque o controle de intensidade parcial pertence à
aplicação direta, não à configuração do filtro não destrutivo.
A composição parcial tem teste nativo KisPainterTest::testFilterIntensityCopy
(0%, 50%, 100%, seleção suave e alfa), que requer build com testes.

### Aparência de camada

LayerBox acrescenta uma lista compacta com dez IDs de mesclagem do
KoCompositeOpRegistry. Os modos são validados pelo espaço de cor de
composição da camada pai. All mostra o KisCompositeOpComboBox original,
incluindo favoritos e demais categorias; um modo incomum selecionado
continua identificado na lista compacta. A escolha passa por
KisNodeManager::setNodeCompositeOp e seus comandos de undo nativos.

O slider original e o menu 0/25/50/75/100% enviam a opacidade de camada
para KisNodeManager::setNodeOpacity. O compressor retém o nó de origem,
valida sua árvore e documento antes de aplicar e limpa pendências na
troca de canvas (se o documento anterior ainda estiver ativo, confirma
antes de desligar). Uma alteração pendente que já não pertença à vista
ativa é descartada para evitar edição de outra obra.

Alpha lock reflete KisPaintLayer::alphaLocked; Clip reflete
KisLayer::alphaChannelDisabled (herança alfa). Os botões encaminham
para toggle_layer_alpha_lock e toggle_layer_inherit_alpha por meio dos
aliases Studio, sem escrever flags diretamente. Clip group chama
create_quick_clipping_group, que organiza as camadas e cria uma camada
de pintura com herança alfa. Herança alfa usa a composição abaixo no
mesmo grupo. A criação de grupo permite seleção editável de camadas
irmãs; os outros controles rápidos exigem uma camada ativa única e
documento gravável. Grupos pass-through não têm mesclagem/recorte rápido.
Os controles refletem estado real em mudanças do modelo, undo/redo e
troca de documento. As ações e o combo avançado nativos continuam acessíveis.

### Interface contextual

KisStudioContextModel classifica os IDs reais de KoToolManager: Brush,
ShapePaint, Color, Selection, Transform, Move, Text, Vector, Guides e
Other. None é reservado para ausência de documento ou tela que não pertence
à janela ativa. O modelo não registra ferramentas nem altera o motor.
KisStudioContextBar é criado depois de todos os comandos Studio e antes da
criação do XMLGUI, mantendo uma lista de aliases exclusivos studio_ctx_*.
Somente a visibilidade de cada apresentação contextual é alterada; o
QAction original, os aliases Studio de outros menus, os dockers e os
atalhos continuam intactos. O clique revalida o contexto e o estado do
comando fonte. Unknown/plugin tools mantêm Tool Options e Layers.

Tool Options usa sharedtooldocker quando configurado como docker e
show_tool_options (popup nativo) na configuração alternativa. A opção
Layers e Text Properties usa as ações de visibilidade dos dockers
originais. A barra fixa Quick selection permanece configurável; o XML
novo apenas altera seu padrão para oculto. O layout salvo pelo usuário
pode substituir esses padrões.

Os dois KisDoubleSliderSpinBox do contexto de pincel leem e escrevem o
KisCanvasResourceProvider atual (tamanho em pixels, opacidade de 0 a 1);
não gravam estados de pintura próprios. A troca de ferramenta, canvas,
documento, nó e recurso agenda a atualização. Os sinais dos widgets são
bloqueados ao refletir valores nativos. O destino é validado novamente ao
editar (controller ativo, canvas, camada, tool ID, provider, preset e
permissão de pintura). Uma mudança de destino desarma uma edição pendente
até novo gesto de entrada, para evitar aplicar um arraste anterior a
outra obra. A barra não substitui os parâmetros avançados e não força
abertura/fechamento dos dockers. O teste Qt isolado cobre classificação,
transição de visibilidade, estado e revalidação do alias; a integração com
a tela real ainda depende da homologação gráfica.
