# Interface própria — implementação em andamento

### Integração da interface Paint (seleções)

A interface Paint fixada em `interface/paint/AttachPaint.cmake` mantém sua
máscara de seleção e histórico de edição. A ponte `NativeRaster` converte a
cobertura alfa para a resolução real da camada e a entrega ao adaptador
antes de cada operação, inclusive quando a mesma imagem está em cache.
Pincel básico, borracha, degradês linear/radial e os filtros raster
conectados usam essa máscara no Krita. Uma máscara totalmente vazia impede
edição; remover a seleção volta a liberar toda a camada. Prévia de filtro
não modifica a obra até confirmar; cancelar preserva os pixels.
O teste `--native-smoke` inclui laço, cobertura parcial, seleção retirada,
prévia e histórico de pincel/borracha/degradê/filtro.

### Continuação: ferramentas e comandos raster

- Laço e polígono delimitado usam a seleção poligonal do adaptador.
- Varinha e balde usam seleção contígua/por cor semelhante do Krita
  no modo comum. Referência ativa, específica e mesclada continuam sendo
  escolhidas pela interface. A camada C++ calcula a cobertura de opacidade
  e transparência e usa o preenchimento nativo para limitar a região.
- Os quatro modos do balde e a caneta especial delimitada compõem os
  pixels usando seleção nativa (incluindo apagar e preencher por trás).
  Interseção com a máscara anterior e expansão continuam preservadas.
- Pincel, degradê, preenchimento, filtro e colagem enviam o bloqueio alfa
  ao adaptador. A borracha continua indisponível em camada alfa bloqueada.
- Copiar/cortar, limpar, colar, inverter cores (inclusive seleção),
  espelhar camada inteira e mesclar camadas raster normais usam a ponte
  nativa. A camada, histórico e posicionamento continuam sob controle da
  interface Paint, sem substituir o modelo de projetos.
- A validação `--native-smoke` cobre a varinha, o balde, o recorte,
  preenchimento delimitado, a composição com bloqueio alfa e o espelho;
  `engine-smoke` verifica cobertura, preenchimento/erase/behind, composição
  e histórico em nível de adaptador.

A máscara de interação usa a grade de pixels da obra. Gestos e imagens fora dos
limites ou modos nativos podem recorrer ao caminho anterior. As seções a seguir detalham as integrações de seleção, vetores, materiais,
presets e efeitos. A
apresentação visual e o núcleo fixado do Krita permanecem intactos.

A interface é um aplicativo Qt Widgets em C++17. Ela consome exclusivamente a
API pública de `rebuild::Document`; o código original do Krita permanece
imutável. A revisão de experiência congela novas ferramentas e reorganiza
as existentes. A área de desenho tem uma superfície contínua, com controles
independentes do enquadramento: trilho flutuante estreito (82 px lógicos)
com ícones e nomes lado a lado, grupos funcionais e rolagem vertical; painel
contextual inferior e uma ilha central de ações de largura limitada.
O topo concentra Biblioteca, título da obra, assistências, filtros, modo
desenho, zoom e o menu de documento; Arquivo, Editar e Camada mantêm
os comandos e atalhos existentes.
As propriedades aparecem no painel contextual conforme a ferramenta e
rolam em janelas estreitas. Desfazer/refazer têm ícones próprios e nomes
acessíveis; cor atual, histórico, favorito e camadas permanecem na ilha
inferior. O painel claro sobreposto de camadas/histórico fica fechado por
padrão, com miniaturas, botões de visibilidade e fechamento no topo.
Os controles têm áreas reservadas: trocar ferramentas, rolar propriedades
ou abrir/fechar camadas não altera dimensões, centro ou zoom do canvas.
F7 alterna camadas; F11 oculta ferramentas, painel e faixas inferiores
sem esconder a navegação. O clique direito com o pincel recolhe a cor
usando o mesmo adaptador do conta-gotas, sem trocar a ferramenta ou
adicionar uma edição ao histórico. Atalhos de uma letra são restritos
ao foco do canvas para não capturar texto. O editor de texto não modal
usa uma superfície clara com prévia nativa e permanece acima do painel.
A matriz de pesquisa está em [EXPERIENCE_REFERENCE.md](EXPERIENCE_REFERENCE.md)
(E01, E03 e C02). As proporções e cores são provisórias; exigem
validação visual e teste com mesa digitalizadora, não são identidade
artística definitiva.

O objetivo de produto e os critérios de aceitação estão em
[PRODUCT_SCOPE.md](PRODUCT_SCOPE.md). Esta descrição registra o estado atual,
não um desenho definitivo nem uma declaração de paridade. A interface deve
evoluir para o fluxo familiar de ilustração do ibisPaint, com apresentação
provisória visualmente distinta; não deve se consolidar como um editor
desktop genérico. A identidade artística definitiva fica para depois da
aprovação dos fluxos de uso pelo criador.

## Fluxo implementado

- Pincel, borracha, conta-gotas, preenchimento e cor atual; histórico de cores
  da sessão e favoritos persistentes.
- Catálogo de pincéis nativos aberto sob demanda, busca pelo nome, ordem
  alfabética, favoritos e até 16 presets recentes persistentes. Pincel e
  borracha mantêm seus próprios presets, tamanhos, opacidades e estabilização
  durante a sessão, inclusive ao trocar de documento. Eventos de tablet
  fornecem pressão, inclinação, rotação e pressão tangencial ao motor nativo.
  A busca pode filtrar por motor. Além de Pixel, o catálogo admite presets
  compatíveis de mistura de cores, curva, grade, cerdas, hachura, esboço,
  spray, partículas, deformação, marcador rápido, forma experimental de cor
  sólida, mapa normal tangente, filtros de pintura e clonagem a partir das
  bibliotecas do Krita. MyPaint é detectado quando seu plugin e presets
  compatíveis estão instalados. Mistura, deformação, filtro, clone, forma,
  normal map e MyPaint não entram no catálogo da borracha.
  A clonagem usa a origem indicada com Ctrl+clique ou o botão Origem na
  tela; cada gesto mantém o deslocamento a partir dessa origem e amostra
  uma camada de origem identificada mesmo após mudar ou reordenar as
  camadas. A opção Mesclada captura a projeção confirmada inteira; a
  remoção da camada de origem invalida o ponto selecionado.
  Pincéis Pixel com máscara secundária usam os dois paintops e o compositor
  de máscara do Krita, compilado sem alterações e sem vincular seu editor.
  O editor de preset permite desligar a máscara numa cópia.
  A importação .myb usa o leitor MyPaint nativo e guarda o resultado como
  .kpp, preservando o preset original.
  O marcador e a forma usam um dispositivo nativo
  temporário e compõem seus dabs na seleção com a opacidade indicada.
- Editor de preset nativo: fluxo, ângulo, espaçamento fixo ou automático,
  formato/proporção/dureza/densidade da ponta automática, dinâmica de
  tamanho/opacidade e escolha/escala de textura quando o motor oferece
  suporte. Prévia feita com o motor, importação/exportação .kpp e salvamento
  de uma nova cópia no catálogo de recursos, preservando o original.
  A ponta de imagem existente continua utilizável, mas ainda não há
  importação/edição individual da imagem da ponta.
  O pincel básico mantém sua geometria de largura constante.
- Sessão nativa de pintura durante o gesto: uma cópia temporária mantém o
  paint op, a distância e as fontes aleatórias do Krita entre os eventos.
  A interface atualiza apenas os blocos de composição modificados (256 ×
  256 pixels) em lotes de aproximadamente 40 ms, sem sobrepor um traço
  genérico. Blocos anteriores são mantidos durante o gesto. A confirmação
  copia somente as regiões sujas na transação nativa. A estabilização centrada aguarda
  pontos futuros e termina a cauda ao soltar. O pincel básico recompõe a
  união do caminho a partir dos pixels originais, mantendo a opacidade em
  sobreposições. Seleção, recorte, mesclagem, simetria e borracha aparecem
  na prévia; soltar confirma uma operação de histórico, Esc cancela.
  Não há garantia de 25 FPS em telas ou pincéis pesados.
- Zoom sob o cursor, ajuste à janela, deslocamento com botão central ou
  ferramenta Navegar ou Espaço pressionado. Modo desenho (F11) oculta
  temporariamente os painéis. Ícones próprios e contorno de tamanho do
  pincel facilitam o uso. O estado definitivo só é alterado ao soltar o
  ponteiro.
- Lista de camadas com miniaturas, visibilidade, ordem, nome, opacidade,
  mesclagem, recorte e bloqueio alfa. Cada linha mostra miniatura, nome,
  modo/percentual, tipo e proteções. O olho altera a visibilidade sem
  selecionar a camada. A alça à direita reordena por arraste (Esc cancela,
  rolagem automática nas bordas), preservando a identidade da camada ativa.
  As ações num menu de contexto e no botão de operações incluem renomear,
  duplicar, subir/descer, limpar e rasterizar mediante confirmação. Pintura,
  vetor e exclusão continuam diretos. O slider de opacidade sincroniza o
  valor numérico e confirma uma operação de histórico ao soltar; a
  composição só muda na confirmação, não durante o arraste.
  Camadas vetoriais identificadas pelo tipo e contagem de objetos.
  O seletor da camada permite editar e excluir
  textos individualmente. A ferramenta Texto cria uma camada vetorial
  automaticamente quando a camada atual é raster; na vetorial, clicar
  no vazio insere outro texto e clicar no existente abre seu editor.
  A faixa contextual de Texto também seleciona os textos da camada ativa
  sem abrir o painel de camadas, inclusive os sobrepostos. + Texto arma
  uma inserção no ponto escolhido (Esc cancela); clicar diretamente no
  vazio continua funcionando. Editar, Transformar, Duplicar e Excluir têm
  como alvo apenas o objeto selecionado. A duplicação usa uma cópia
  editável de seu estilo e um pequeno deslocamento visual.
  A edição não-modal na tela tem prévia do motor nativo, abas Fonte,
  Aparência, Parágrafo e Fundo, pesos de fonte e Aplicar/Cancelar. O painel
  procura ficar do lado oposto ao ponto de inserção e se ajusta ao
  redimensionamento; controles internos rolam se faltarem espaço.
  A troca de ferramenta, a edição de camadas e o salvamento exigem
  confirmar ou cancelar o rascunho primeiro. Fundo oferece cor com alfa e
  margens horizontais/verticais, com prévia nativa e transformação conjunta.
  O menu contextual Ordem move o objeto dentro da camada vetorial (um nível
  ou para os extremos), com desfazer/refazer. Em Parágrafo, Escrita permite
  horizontal ou colunas verticais com caracteres em pé (da direita para
  a esquerda ou vice-versa). Selecione caracteres no campo de texto para
  aplicar negrito, itálico ou cor só ao trecho; Limpar restaura o estilo
  geral nesse trecho. Fonte/tamanho/contorno continuam globais ao objeto.
  Os estilos e a direção persistem no projeto v8; quebra automática e
  formatação de fonte/tamanho por trecho ainda não estão implementadas.
- Duplicar camadas preserva pixels, propriedades e objetos de texto
  editáveis independentes. Limpar pixels respeita a seleção e bloqueio alfa;
  há modos de mesclagem adicionais do motor, com labels em português.
- A ferramenta Especial oferece presets nativos de deformação, como
  Distort Move, Grow e Shrink, em perfil separado do pincel.
- Degradê dedicado: arraste a direção na tela, com modos linear, radial,
  quadrado, cônico e bilinear; repetição, espelhamento, inversão, opacidade
  e cor final ou transparência. Renderização, máscara e composição nativas,
  prévia temporária em telas até 4 megapixels; Esc cancela.
- Clonagem em ferramenta independente, com origem por Ctrl+clique e
  seleção de origem mesclada ou de camada.
- Menu contextual de seleção e atalhos Ctrl+X/C/V para copiar pixels da
  camada ou composição, recortar com máscara e colar em nova camada
  selecionada e pronta para mover. Texto copiado como pixels não altera sua
  origem vetorial. Colar preserva a colocação interna ou centraliza imagens
  externas. O histórico restaura a seleção e a camada.
- Biblioteca em tela cheia, aberta na inicialização, separada do editor: projetos
  locais com miniaturas persistentes (sem limite artificial de 24 recentes),
  pastas aninhadas, seleção múltipla para mover entre pastas, prévia e detalhes.
  A grade ocupa toda a largura da biblioteca; a faixa inferior de seleção
  aparece apenas quando há obra/pasta selecionada, com miniatura, título,
  metadados e ações relevantes à seleção (Editar/Abrir pasta, Visualizar,
  Exportar, Mover seleção e Organizar). Galeria com miniaturas maiores,
  contagem da pasta, retomada da sessão no cabeçalho e estado vazio centralizado.
  O caminho físico permanece no tooltip dos detalhes. Não há painel
  lateral vazio permanente. A visualização ampliada usa superfície
  neutra clara, sem alterações nas operações de arquivo.
  O menu Organizar renomeia títulos/pastas, duplica um ou mais projetos como
  arquivos .rebuild independentes e permite enviar/restaurar referências da
  lixeira. As pastas e a lixeira são virtuais: não movem nem excluem arquivos
  ou sidecars no disco; o projeto aberto não pode ser ocultado. A renomeação
  altera o título da biblioteca, não o nome físico do arquivo. Arquivos ausentes
  permanecem identificáveis. A visualização ampliada usa a projeção nativa
  do projeto salvo, navega pelas obras da pasta, permite ajustar/tamanho real,
  editar e exportar PNG/JPEG/WebP/PSD sem trocar a sessão atual. Duplicação,
  visualização e exportação usam a última versão salva, não rascunhos abertos. Os desenhos
  novos/importados pela biblioteca são salvos em Projects no AppData do usuário
  antes de substituir a sessão atual. O editor continua disponível pelo botão
  «Continuar desenho»; retornar à biblioteca mantém a sessão, incluindo histórico,
  zoom e rascunho de texto. A troca de obra/encerramento solicita confirmação de
  alterações não salvas. A criação de tela separa a lista de presets
  (ilustração, quadrinhos, papel) da prévia proporcional atualizada em tempo
  real; permite dimensões personalizadas em pixels, troca de orientação e
  confirmação/cancelamento explícito. Nenhum DPI fictício é salvo: os presets
  de papel ainda representam dimensões em pixels. O formato de projeto é
  inalterado.
- Laço e varinha mágica acessíveis diretamente. Misturar e Desfocar
  ativam presets Blender Basic e Blender Blur do motor colorsmudge.
  Formas desenha linhas, retângulos e elipses com espessura/opacidade,
  contorno ou preenchimento nativos nas camadas raster.
- Texto com fonte, cor, contorno, alinhamento, peso, espaçamento, escala e
  rotação. Mover abre alças de escala nos oito pontos, mantendo a proporção
  nos cantos por padrão e permitindo esticar cada eixo nos lados ou nos
  cantos livres. Espelhamento e diálogo numérico de translação, escala e
  rotação funcionam tanto para texto quanto para seleção raster. Texto
  continua editável inclusive após espelhamento ou estiramento já rotacionado,
  com a inclinação afim gravada no projeto. Cada gesto confirmado é reversível.
- Seleção retangular, elíptica, laço livre, polígono por cliques (Enter,
  duplo clique ou retorno ao primeiro ponto para fechar; Esc cancela),
  varinha mágica (região contígua)
  e cores similares (tela inteira), com máscaras nativas e contorno real.
  Tolerância 0–255 e amostragem na camada atual ou imagem composta.
  Substituir, adicionar, subtrair e intersectar máscaras; seleção total,
  inversão e cancelamento. Antisserrilhado configurável e suavização
  gaussiana de 1–64 px durante a criação ou sobre a seleção existente.
  Todas as operações confirmadas são reversíveis pelo histórico.
  Alças de movimento, escala e
  rotação têm prévia nativa de pixels e texto editável sobre a composição
  (até 4 megapixels). A prévia usa uma cópia temporária, sem gravar histórico;
  Esc cancela o gesto antes da confirmação. Telas maiores usam apenas a caixa
  durante o arraste.
- Mover no modo Livre transforma todo o conteúdo raster da camada quando não existe seleção, sem criar uma máscara artificial no documento ou histórico. Uma seleção existente continua limitando a operação.
- Mover também oferece perspectiva com quatro vértices e deformação com
  malha Bézier nativa 3 × 3. Arraste os pontos da seleção raster, em
  várias etapas; Aplicar ou Enter confirma uma única operação de histórico,
  e Cancelar ou Esc descarta tudo. A prévia nativa recompõe pixels e máscara
  sem alterações no documento (até 4 megapixels). Células cruzadas ou
  excessivamente comprimidas são rejeitadas. Texto permanece editável no
  modo Livre: perspectiva e malha exigem pixels selecionados, sem
  rasterização automática de texto.
- Réguas, perspectiva e simetria configuráveis; guias visíveis no canvas.
- Filtros com parâmetros e prévia temporária no canvas; confirmar aplica
  a operação, cancelar restaura a projeção anterior.
- Desfazer/refazer e histórico navegável; novo projeto com dimensão escolhida,
  abrir/salvar .rebuild, recuperação automática de projetos já nomeados,
  abrir/importar/exportar PNG, JPEG, WebP e PSD dentro dos limites do adaptador.

## Próximos passos

A meta é paridade de fluxo, não reprodução visual de outra aplicação.
Ainda faltam inserção/exclusão de nós em curvas existentes, tempo de produção/estatísticas na biblioteca, exclusão definitiva opcional com confirmação (a lixeira atual é não destrutiva), recuperação de sessões nunca salvas, alças de tangente e malha de densidade configurável, prévia econômica em telas
grandes para transformação, presets que exigem recursos de tela e preenchimento de forma por padrão, editor de curvas de sensor completo, atalhos configuráveis, ajustes de ergonomia e teste físico com
mesa digitalizadora no Windows. A CI pode montar um ZIP portátil e um instalador de desenvolvimento, com teste de execução fora do prefixo MSYS2.

A CI compila `rebuild-studio`, executa a suíte do adaptador e um teste de
interação gráfica offscreen (`rebuild-ui-smoke`). O teste abre a janela,
faz um traço por eventos de ponteiro, desfaz/refaz, cria e recorta camadas,
seleciona/inverte, cria dois textos na mesma camada vetorial e edita um
deles independentemente por meio do editor na tela. Também movimenta,
redimensiona e gira texto, transforma a seleção raster com prévia,
testa elipse, laço, polígono, varinha mágica, cores similares, combinação de máscaras,
espelhamento, escalas independentes, prévia de texto, suavização, perspectiva e malha com múltiplos pontos, verifica histórico, cancelamento, modo desenho e navegação temporária. O relatório também inclui
uma captura PNG da janela após as transformações de texto. O grupo
`text_workflow` verifica inserção, seleção, duplicação, cancelamento,
transformação, histórico, tipografia e leitura do arquivo salvo; gera
capturas do editor em tamanhos normal e reduzido. Também verifica
a prévia nativa de traços sem confirmação, cancelamento, perfis independentes,
busca, favoritos, recentes, edição e persistência de variantes .kpp, motores adicionais e prévia esparsa em canvas 4096 × 4096. Isso não substitui
testes manuais em diferentes resoluções e com hardware real.


### Curvas de pressão e pontas PNG

O editor de pincéis de pixel oferece curvas independentes de tamanho e
opacidade. Clique no gráfico para inserir um ponto; arraste para ajustar e
use o botão direito para remover pontos internos. Os extremos mantêm pressão
0 e 100%; são permitidos até 16 pontos. O gráfico usa a interpolação cúbica
nativa do Krita. **Original** restaura a configuração do preset; editar uma
curva que possui sensores avançados substitui esses sensores por pressão.

Na seção **Ponta de imagem**, selecione uma ponta PNG instalada ou importe
uma nova imagem PNG (até 2048 × 2048 pixels, 16 MiB). Em luminosidade, pixels
escuros produzem tinta; em silhueta, o canal alfa define a cobertura.
A importação registra uma máscara no catálogo nativo e a cópia do preset
referencia esse recurso; o pincel original não é alterado. A importação
persiste a ponta mesmo que o editor seja cancelado. Formas automáticas são
substituídas quando se escolhe uma ponta de imagem; espaçamento e ângulo
continuam disponíveis. A troca de pontas e edição de pressão são restritas
ao motor Pixel, não aos motores especiais. O export .kpp usa a serialização
nativa do Krita.

### Formas vetoriais e quadros

**Formas** oferece linha, retângulo, elipse, triângulo, losango, estrela e
retângulo arredondado. Marque **Vetorial** para criar um objeto de caminho
privado do adaptador, renderizado pelo KoPathShape nativo. Sem essa opção,
a ferramenta pinta na camada raster usando as operações existentes.
A ferramenta **Quadros** cria uma grade de retângulos vetoriais pelo gesto
de arrastar, com quantidade de linhas e colunas, espaço, borda e fundo
branco ou transparente. A grade inteira é uma mudança de histórico.
Cada quadro pode ser selecionado, movido, redimensionado, girado, excluído
ou editado pelo seletor de objetos. Textos e formas coexistem na mesma camada.
O formato .rebuild v4 preserva a ordem e as propriedades de ambos.
Em **Quadros**, escolha **Dividir quadro** e arraste uma linha sobre o
quadro convexo selecionado. A distância entre as duas partes é controlada
pelo ajuste Espaço; cada parte conserva a transformação e o estilo.
A ferramenta **Vértices** oferece alças reais na tela para editar linhas e
polígonos (retângulos, losangos, triângulos e estrelas passam a ser polígonos
livres ao alterar um vértice). Esc descarta o gesto; a prévia nativa está
disponível até 4 megapixels. A ação **Selecionar interior** gera uma seleção
nativa da forma fechada; selecione uma camada raster para desenhar dentro
dos limites. É uma seleção editável, não uma máscara permanente vinculada
ao quadro. Não há ainda divisão de formas côncavas
ou recorte automático vinculado. Formas vetoriais não são limitadas pela
seleção raster ou simetria. Polígonos personalizados são persistidos no
formato .rebuild v5.

### Curvas Bézier

Selecione **Curvas** e clique para inserir pontos; arraste ao inserir para
definir as duas tangentes simétricas. A prévia não altera o histórico.
Enter ou **Aplicar** cria um único objeto vetorial; Backspace remove o último
ponto, Esc cancela. É possível criar caminhos abertos (mínimo 2 pontos) e
fechados (mínimo 3), com espessura, cor e preenchimento opcional. Na
ferramenta **Vértices**, altere os pontos ou marque **Tangentes** para
arrastar as alças. **Vincular alças** mantém a simetria; desmarque para
editar uma alça independentemente. Use Mover para transformar a curva e
as propriedades da forma para mudar as cores e abrir/fechar o caminho.
Curvas fechadas também aceitam seleção nativa do interior. As curvas
permanecem editáveis no formato .rebuild v6. A prévia de edição usa o
motor nativo até 4 megapixels; acima disso exibe alças e contornos.
Ainda falta editar a quantidade de pontos de curvas já confirmadas.

### Transformação raster na interface Paint

Aplicar envia movimento, escala uniforme e rotação, perspectiva de quatro
cantos ou malha Bézier ao adaptador. A malha aceita de 2 a 12 divisões
independentes por eixo. A seleção acompanha os pixels, inclusive ao
desfazer/refazer. Sem seleção, o alvo é o conteúdo da camada e a operação
não cria uma seleção. Materiais continuam editáveis no fluxo anterior.

A prévia de arraste usa Qt e pode diferir do resultado nativo, especialmente
na malha. Suavizar pixels escolhe bilinear ou vizinho mais próximo na
transformação livre. Os deformadores usam a interpolação do Krita.
Uma grade inválida ou fora dos limites mantém o painel aberto e preserva
a camada. A ponte aceita até 64 milhões de pixels e 16384 por eixo e escala de 1% a 500%.
O teste --native-smoke aciona Aplicar nos três modos e verifica cancelamento,
histórico, máscara e pixels fora da seleção.

### Texto e quadros editáveis

O Paint mantém as listas de texto e quadros de cada cel no histórico e no JSON
da galeria. NativeVectors envia primeiro os polígonos dos quadros e depois os
textos, na ordem visual, para uma camada vetorial de trabalho. O adaptador
converte os centros em origens SVG usando os limites do texto com o fundo.
A troca do conjunto é atômica. A tela e a exportação reutilizam a projeção
até uma mudança nos objetos, nas dimensões ou no modo de cor. A camada de
pintura permanece separada. As alças de edição continuam na interface.

O espaçamento percentual entre letras é aproximado pela largura média da fonte.
Se algum objeto exceder os limites do adaptador (por exemplo, texto acima de
4096 unidades UTF-16 ou polígono com mais de 128 vértices), ou se a tela exceder
8192 por eixo, o Paint desenha o conjunto pelo caminho Qt anterior.
O teste --native-smoke cria duas legendas pelo painel, verifica o quadro na
projeção, edita texto e vértice, desfaz, refaz e edita após reler o JSON.

### Borrar e Desfoque locais no Paint

Na camada raster ativa, Borrar arrasta os pixels com uma ponta circular
suave e cópias sucessivas do dispositivo de pintura do Krita. Desfoque
combina a cobertura do traço com a seleção antes de aplicar o filtro
gaussiano nativo. O controle Grau de desfoque aumenta o raio de 5% a 50%
da espessura, limitado ao intervalo de 0,5 a 100 pixels.

Durante o arraste, a tela mostra o resultado provisório na camada ativa.
O cálculo usa uma cópia do percurso e a região original ao redor do traço.
O intervalo entre atualizações varia de 50 a 300 ms conforme o custo da
última prévia. A guia aparece enquanto a primeira amostra não está pronta.
Ao soltar, a interface aplica
o resultado em uma etapa de histórico. Cancelar mantém a imagem anterior.
Ambos usam opacidade, seleção e bloqueio de alfa. A ponta padrão é redonda e mede de 1 a 512 pixels no raster.
Os ajustes dinâmicos são descritos abaixo. O teste --native-smoke
verifica a borda entre duas cores, cancelamento, seleção, alfa e histórico.

### Pressão e textura no Paint

Pincel, Borracha, Borrar e Desfoque recebem a pressão de eventos de caneta
Qt. A curva das preferências usa a transferência do adaptador até 16 pontos
e interpolação linear para curvas maiores do Paint. Mouse e pressão desativada ignoram a curva de pressão. A aba Dinâmica controla espessura e
opacidade por amostra. Em Desfoque, Pressão — desfoque modula a intensidade
local. Em Borrar, a pressão limita a área afetada, com passo de arrasto fixo.

A cobertura aceita pontas desenhadas ou importadas (alfa ou luminância
invertida para imagens opacas), elipse, Papel e Grão. A textura aceita escala, tamanho absoluto, ângulo, opacidade, inversão e limite
inferior. A largura dinâmica varia até 512 pixels de raster.
O Paint mostra a prévia de pincel e borracha durante o arraste e aplica
a cobertura combinada com a seleção pelo adaptador ao soltar. Borrar e
Desfoque também simulam a cobertura durante o arraste. O teste --native-smoke usa eventos
sintéticos de caneta, verifica pixels e histórico e compara as texturas.

### Velocidade, movimento da textura e forma da ponta

No Pincel, Borracha, Borrar e Desfoque, a aba Dinâmica combina velocidade
e pressão. Valores positivos aumentam a espessura ou a opacidade com a
velocidade até o máximo definido na barra. Valores negativos invertem a
resposta. Zero desliga o ajuste. Em Desfoque, a velocidade também pode
modular a intensidade local do efeito.

O Paint mede a distância na tela e o tempo dos eventos Qt de mouse ou
caneta. A resposta chega à metade a 1 pixel lógico por milissegundo e
é suavizada ao longo de 12 ms. O primeiro contato tem velocidade zero.
A 100% de influência positiva é necessário mover a ponta para marcar.

Em Textura, Movimento em 0% fixa Papel ou Grão na tela de desenho.
Em 100%, a textura acompanha o deslocamento da ponta desde o início
do gesto. Suavizar textura usa interpolação bilinear. Em Forma, a ponta
aceita proporção, ângulo inicial e rotação pela direção do movimento.
Suavização de bordas controla o contorno das pontas geométricas.
O teste --native-smoke compara os pixels em percursos idênticos com
tempos diferentes e verifica os ajustes de textura e proporção.

### Estabilizador e afinamento no Paint

Pincel, Borracha, Borrar e Desfoque usam o perfil geral ou a substituição
da ponta ativa. Em Tempo real, o adaptador estabiliza uma janela de até
13 amostras com atraso de uma amostra. O ajuste Traços rápidos complementa
a intensidade constante conforme a velocidade. O modo antigo usa o valor
de 0 a 10 convertido para a escala de 0 a 100. Após o traço suaviza o
percurso completo ao soltar. Em Borrar e Desfoque a prévia recalcula o
percurso provisório sem alterar as amostras de entrada.

Forçar afinamento usa as distâncias ao longo do percurso final e aplica
os comprimentos inicial e final em porcentagem, com curva suave ou linear.
O resultado final aparece ao soltar. Toques sem deslocamento conservam a
ponta. O teste --native-smoke compara um pico com e sem estabilização,
a substituição por ponta, extremidades, afinamento e histórico.

### Formas de arraste no Paint

Em Formas, escolha Reta, Retângulo, Círculo, Polígono, Seta fina, Elipse
ou Retângulo arredondado. Arraste com Pincel ou Borracha. A guia mostra
o contorno e confirma a forma em uma única etapa de histórico. Livre restaura o desenho manual. A seleção e o bloqueio
de alfa seguem as regras do pincel e da borracha.

Há preenchimento com cor atual ou independente, suavização do preenchimento,
3 a 16 vértices e raio dos cantos. Traçar com o pincel usa a ponta e a textura
com a pressão inicial, sem simular velocidade nos segmentos gerados.
O teste --native-smoke cobre as sete formas, cancelamento, seleção,
preenchimento, borracha e desfazer/refazer. Na seta com pincel,
a ponta pode seguir em um traço ou em dois, saindo da ponta ou das
extremidades. A direção é perceptível com pincéis direcionais assimétricos.

### Bézier, Polilinha, Balão e Forma inteligente no Paint

Com Pincel ou Borracha, escolha Bézier ou Polilinha e clique para inserir
até 128 pontos. Em Bézier, arraste ao inserir para definir as tangentes
simétricas. Backspace remove o último ponto, Esc cancela e Enter, clique
duplo ou botão direito conclui. As alças aparecem durante a construção.
Balão usa o retângulo do arraste, com cauda inferior à esquerda.
A confirmação segue a opção Manter forma editável. O preenchimento de
um caminho aberto liga as pontas pela reta entre elas.

No modo Livre, ative Forma inteligente. Faça o gesto e mantenha a ponta
parada pelo tempo escolhido (0,10 a 5 segundos). Ao reconhecer, a guia
substitui a prévia livre. Solte para aplicar ou use Esc para cancelar.
Soltar antes da pausa ou não obter correspondência preserva o traço livre.
O reconhecimento local compara amostras equidistantes com reta, círculo,
elipse e retângulo alinhados aos eixos, polígono regular, Bézier e polilinha.
As prioridades influenciam a escolha entre candidatos próximos. Zero exclui
o candidato. Os ajustes de correção controlam a simplificação dos pontos e,
para Bézier, as tangentes. Gestos menores que 12 pixels de tela e rabiscos
muito longos em relação ao tamanho do desenho ficam livres.

O teste --native-smoke verifica cliques e tangentes, confirmação e cancelamento,
histórico, cauda do balão, pausa, traço livre e prioridade entre círculo e elipse.

### Editar formas confirmadas

Em Formas, **Manter forma editável** vem habilitado. Ao confirmar uma forma
com Pincel, o Paint usa a camada vetorial ativa ou cria uma camada **Formas**
acima da camada raster. Novos objetos reutilizam a camada Formas imediatamente
acima se ela estiver visível e desbloqueada. O pincel continua na camada de
origem. A geometria reconhecida pela Forma inteligente também é preservada.

Em **Vetor**, clique no contorno ou no preenchimento de uma forma para
selecioná-la. Arraste o objeto, um vértice ou uma alça de Bézier. Esc cancela
o arraste. Atributos da forma altera as cores e a espessura. Os comandos
permitem espelhar, mudar a ordem, excluir, converter em curva ou polilinha,
abrir e fechar contornos. Simplificar remove vértices próximos da reta em
segmentos sem tangentes. A borracha vetorial aceita Linha inteira. Também é possível cortar trechos nas interseções.

Objetos e subcaminhos cúbicos são salvos por camada e por quadro. Projetos
com objetos usam PaintInterface-project-3 e requerem esta versão ou posterior.
O leitor continua aceitando as versões 1 e 2. Não há vetorização retroativa
de pixels. Com a opção desligada, Traçar com o pincel, seleção raster, alfa
bloqueado ou Borracha, use uma camada raster. O resultado nesses casos é
pintura em pixels. A projeção nativa aceita até 8192 pixels por eixo e traço
até 512 px. A prévia durante o arraste usa Qt.

O teste --native-smoke confirma duas formas na mesma camada, altera a
tangente de uma sem modificar a outra, move vértice e objeto, verifica
ordem, cores, histórico, bloqueio e reedição após importar um .paintproj.

### Seleção múltipla, cortes e canetas vetoriais

Em Vetor, arraste a partir de uma área vazia para selecionar as formas
atingidas na mesma camada. Ctrl ou Shift + clique alterna uma forma.
Arraste um contorno selecionado para mover o grupo. Esc cancela o movimento.
Atributos da forma altera apenas o atributo escolhido no grupo. É possível
espelhar, excluir ou mudar a ordem do grupo, preservando a ordem relativa.
Simplificar, converter em curva ou polilinha, abrir e fechar contornos
também funcionam em grupo. Desfazer reverte o comando inteiro.

Para editar um vértice, selecione somente uma forma. Dê duplo clique no
traço com Selecionar vetor para acrescentar um ponto sem mudar o desenho.
Em Editar vértices → Comandos dos vértices, Inserir vértice divide ao meio
o segmento seguinte ao ponto selecionado (o anterior no fim de um caminho
aberto). O limite é 128 pontos por caminho. Excluir vértices selecionados
recupera as alças da cúbica original quando as duas metades ainda coincidem
com a divisão e a tangente no ponto é não nula.

Na Borracha vetorial, escolha Até a interseção e clique no trecho.
O corte considera cruzamentos das linhas centrais com outros caminhos
da mesma camada e com o próprio traço, inclusive numa única curva Bézier.
Clique dentro do laço para removê-lo. Cada passagem pelo cruzamento
delimita um trecho. A espessura, o simples toque entre ramos do próprio
traço e a junção de fechamento não contam. Sem cruzamento, o objeto
é preservado. Contornos fechados precisam de dois cruzamentos e perdem
o preenchimento quando abertos. Os trechos restantes continuam editáveis.
O cálculo aproxima as interseções por subdivisão e conserva as curvas
cúbicas ao dividir. As extremidades novas podem ser afinadas ou arredondadas.

Bico usa extremidades planas e junções em ângulo. Feltro arredonda ambas.
Os arquivos .paintproj guardam a caneta por objeto e as extremidades por
caminho. Objetos antigos sem estilo conservam a aparência arredondada.
O teste --native-smoke compara pixels, seleção por caixa, movimento e
cancelamento em grupo, histórico, cortes em retas, curvas e contornos,
e a leitura dos estilos salvos.

### Variação e dispersão da ponta no Paint

Pincel, Borracha, Borrar e Desfoque usam os ajustes da ponta ativa.
A variação de posição desloca a marca dentro de um disco. Espessura e
opacidade variam para baixo a partir do valor do gesto. Ângulo varia até
±180° e espaçamento oscila em torno da distância escolhida em Forma.
O espaçamento acompanha a distância percorrida entre eventos. Em 200%,
duas marcas consecutivas ficam a dois diâmetros de distância com largura
constante e sem variação. O limite opcional restringe o intervalo a 30 px.

Com Dispersão, o diâmetro da ponta delimita a área de distribuição.
Tamanho absoluto usa pixels de raster, limitado ao diâmetro da ponta.
No modo relativo, 5 px equivalem a 5 px numa ponta de 100 px.
Densidade controla a quantidade de partículas (até 24 por marca, zero
desativa a emissão). Desvio negativo concentra no centro e positivo na
borda. Ângulo baseado no centro orienta a partícula radialmente.
Cada gesto usa uma sequência própria, reutilizada ao recalcular o traço.
Desfazer e refazer restauram os pixels. Traçar com o pincel também usa
essas opções em contornos gerados. O teste --native-smoke verifica
espaçamento, limite, densidade, repetição do contorno e histórico.

### Início, fim e acúmulo do traço

Em Básico, a espessura e a opacidade de cada extremidade são percentuais
do valor da ponta. Perfis sem ajuste usam 100% para preservar o traço
uniforme. Forçar afinamento no fim leva a espessura final a zero sem
apagar o ajuste salvo. O primeiro e o último quarto do percurso fazem
uma transição suave para a região central. O cálculo usa a distância
final ao soltar, inclusive com estabilização. Um toque isolado mantém
a ponta normal. Traçar com o pincel aplica os percentuais a cada
subcaminho aberto e preserva a emenda em contornos fechados.

Em Forma, Reduzir opacidade diminui a intensidade ao longo do percurso.
Limitar acúmulo conserva a marca mais forte por pixel. Desativar o limite
sobrepõe as marcas por composição alfa. Somar opacidade tem prioridade
sobre esse limite e soma as contribuições até 100%. Opacidade constante
tem prioridade sobre a soma e desliga as variações de opacidade por
pressão, velocidade e aleatoriedade. A textura, a opacidade do padrão,
os ajustes de extremidade e a seleção continuam valendo. A opacidade da
barra é aplicada uma vez ao gesto completo.

O teste --native-smoke compara pixels nas extremidades, no centro e nas
sobreposições, verifica um contorno gerado e testa desfazer e refazer.

### Borda da ponta e limites de espessura

Em Ajustes, Espessura mínima e máxima limitam o tamanho escolhido na
barra antes da pressão, da velocidade e do afinamento. Se os limites se
cruzarem, prevalece o máximo. Cada ponta usa seus próprios valores.

Em Afinamento, escolha Suave e aumente Grau de desfoque para suavizar
a borda do pincel, da borracha ou da máscara de Borrar e Desfoque.
Os controles inicial, intermediário e final aumentam a suavidade ao
longo do percurso. O perfil é recalculado ao soltar. Um toque ou um
contorno fechado usa o valor intermediário. Variação de desfoque sorteia
um ajuste por marca e o mantém ao recalcular o mesmo gesto.

Pressão e velocidade modulam a suavidade da ponta. Na ferramenta
Desfoque elas continuam modulando a intensidade do filtro gaussiano,
cujo raio segue o Grau de desfoque mesmo com a borda suave desligada.
Em Forma, Borda de alta qualidade (MSAA) usa quatro amostras por pixel
quando Suavização de bordas está ativa, inclusive em pontas de imagem.

### Pincel de água no Paint

Em Pincel → Tipo, escolha Água. Os três controles pertencem à ponta
ativa. Com todos em zero, o traço mantém o comportamento de Mono.

- Mistura de cores combina a cor escolhida com a média de nove amostras
  sob a ponta na camada raster ativa. Pixels transparentes não escurecem
  a tinta. A seleção também restringe a captação de cor.
- Umidade dilui a tinta. Em 100%, a marca conserva 20% da cobertura
  original. A umidade também prolonga o transporte da cor captada.
- Arrasto leva a cor pelo caminho do pincel. A distância percorrida e o
  raio da ponta controlam a troca de pigmento com a camada. Inverter o
  sentido do gesto muda o resultado ao atravessar uma área pintada.

A captação usa os pixels anteriores ao gesto. A prévia não alimenta a
mistura. Ao soltar, o adaptador compõe a tinta colorida com a opacidade
da barra e o bloqueio de alfa. O gesto pode ser cancelado ou desfeito.
Em formas raster, Traçar com o pincel aplica Água ao contorno e mantém
o preenchimento separado. O teste --native-smoke compara as cores,
a diluição e os sentidos do arrasto, além de verificar seleção, bloqueio
de alfa, prévia, cancelamento, histórico e contorno.

### Pincel Duplo no Paint

Em Pincel → Tipo → Duplo, a barra de cores controla o corpo e a sombra
é preta. Ative Selecionar cor da sombra para usar a cor da barra na sombra
e escolher o corpo em Cor do corpo. A amostra no painel usa a mesma
composição do canvas, com espessura de demonstração limitada a 32 px.

- Tamanho da sombra acompanha o diâmetro de cada marca em porcentagem.
  Tamanho absoluto da sombra troca a unidade para pixels do raster.
- Distância usa uma porcentagem da espessura de referência. O ângulo é
  medido no sentido horário a partir da direita. Uma ponta sem ajustes
  começa com sombra a 45°, distância de 25% e tamanho de 100%.
- Textura na sombra aplica o padrão ativo também à sombra.

O corpo inteiro fica acima da sombra. Seleção e opacidade atuam uma vez
sobre a composição. Um único desfazer reverte as duas partes. Em formas
raster, Traçar com o pincel aplica Duplo ao contorno. O teste --native-smoke
verifica cores, posição, tamanho, textura, sobreposição, prévia, seleção,
contorno e histórico.

### Pincel Cor e mesclagem da ponta

Em Pincel → Tipo → Cor, use Editar padrão da ponta para importar a imagem.
O traço usa as cores e a transparência da ponta. Branco opaco também pinta.
Sem imagem, a cor vem da barra. O pincel Mono continua interpretando uma
imagem opaca pela luminosidade invertida. A suavização MSAA pondera as
cores pelo alfa para evitar bordas pretas nos pixels transparentes.

Em Ajustes → Modo de mesclagem, escolha um dos 28 modos da interface.
O pincel usa os pixels da camada raster ativa no início do gesto, sem mudar
o modo da camada. A prévia e a confirmação usam a mesma mistura. O modo
vale para Mono, Água, Duplo e Cor, inclusive no contorno de formas raster
com Traçar com o pincel. O preenchimento segue seu próprio ajuste.
Na amostra do painel, modos diferentes de Normal usam fundo cinza azulado.

O teste --native-smoke compara a prévia e os pixels confirmados nos 28
modos e verifica ponta multicolorida, transparência, seleção e histórico.

### Espessura fixa e amostra da ponta (P02/P03)

Em Forma, Espessura fixa mantém o diâmetro ajustado durante o gesto.
Suspende variação de espessura, pressão e velocidade de tamanho e
afinamento nas extremidades. Desmarcar restaura os efeitos configurados.
Pressão de opacidade, desfoque e dispersão continuam independentes.

A amostra grande de Pincel e Borracha usa a máscara do contorno nativo.
Água atravessa duas faixas de cor para mostrar a mistura e o arrasto.
A borracha remove uma superfície escura sobre fundo claro. A amostra
limita o diâmetro a 32 px e não simula pressão ou velocidade da mão.
Os testes cobrem pressão simulada, histórico e mudança de textura da
borracha pelo painel. A resposta de uma mesa física exige avaliação manual.

### Borrar e Desfoque no painel (P02/P03)

A amostra grande aplica o arrasto de Borrar ou o filtro gaussiano de
Desfoque sobre faixas de cor em um documento temporário. Usa a mesma
operação do canvas, inclusive a máscara dinâmica quando a ponta a exige.
Opacidade zero mostra as faixas originais. O percurso simulado tem 65
posições, intervalos de 8 ms, sem pressão e diâmetro limitado a 32 px.
Durante o arraste de um controle, as atualizações são agrupadas em 50 ms.

O teste --native-smoke altera opacidade e textura pelo painel e confere
os pixels da amostra e a integridade da camada ativa. No canvas, o teste compara a prévia e a edição confirmada sob seleção
com pontas simples e dinâmicas. Também verifica o cancelamento com
atualização pendente e uma única edição no histórico.

### Caneta especial — cópia (F02)

Arraste o centro da mira ou use Alt + clique para definir a origem. Pinte
fora do centro. A origem é capturada uma vez por gesto, antes da prévia.

- Relativa acompanha o deslocamento e volta à mira ao soltar.
- Fixa repete o mesmo recorte em cada marca.
- Móvel acompanha o deslocamento e mantém a nova origem após a edição.

Camada atual lê o raster de destino. Camada específica usa o identificador
da camada escolhida. Tela inclui a composição visível e o fundo da obra.
A seleção limita o destino. O adaptador aplica opacidade e bloqueio de
alfa na composição nativa, em uma única edição. Cancelar descarta a
prévia e mantém a origem.

O diâmetro delimita a amostra. Zoom altera o tamanho no destino. Há
espaçamento, rotação da ponta, rotação da cópia e variação por marca.
As doze pontas usam perfis geométricos aproximados e amostragem pelo
pixel mais próximo. O teste --native-smoke usa eventos de mouse,
compara a prévia e o resultado, verifica seleção e desfazer/refazer.

### Caneta especial — Liquificar (F02)

Arrastar empurra os pixels no sentido do movimento. Contrair e Expandir
aceitam um clique ou percurso. A espessura delimita o alcance, e a
opacidade multiplica a força. Suavizar reduz gradualmente o deslocamento
local da malha. Reverter aplica uma recuperação local mais forte, com
borda suave. Para desfazer exatamente o gesto inteiro, use Desfazer.

O adaptador usa KisLiquifyTransformWorker do Krita. A prévia trabalha
numa cópia da malha. A confirmação recalcula a partir dos pixels originais
e aplica seleção e bloqueio de alfa. Cada gesto alterado gera uma edição.
A malha é temporária. Uma nova obra ou um gesto com outra camada, pixels
diferentes, seleção diferente ou outro bloqueio de alfa inicia nova sessão.
O projeto salva os pixels resultantes, sem a malha de liquificação.

O teste --native-smoke aciona os cinco modos pelo painel e compara prévia,
cancelamento, seleção, direção de arrasto, recuperação, força zero e histórico.

### Laço da Caneta especial (F02)

Preenchimento com laço e Borracha com laço mostram o resultado provisório
durante o gesto. Suavização de bordas calcula a cobertura parcial das bordas.
Desativada, considera o centro de cada pixel. O método usa o número líquido
de voltas do contorno. Voltas em sentidos opostos se cancelam.

- Sobreposição acumula opacidade nas voltas repetidas. Duas voltas a 50% dão 75%.
- Saturação aplica a opacidade uma vez em cada região coberta.
- Exclusão preenche ou apaga apenas as regiões com número ímpar de voltas.

A seleção é aplicada uma única vez. Apagar todas as camadas atua nas camadas
raster visíveis e editáveis, preservando camadas ocultas, bloqueadas, com
alfa bloqueado, materiais editáveis e vetores. Inicie pela camada raster
editável. Sem essa opção apenas a camada ativa é apagada. A confirmação
agrupa os resultados em uma etapa de histórico e cancelar descarta a prévia.

### Gradientes da Caneta especial

Gradiente linear oferece Linear e Bilinear. Gradiente radial oferece Radial,
Quadrado e Cônico. Em Repetição, escolha Sem repetição, Repetir ou Espelhar.
Cor para cor começa com a cor anterior como destino. Cor final permite
escolher outro destino por ferramenta. Restaurar configurações volta ao
padrão. Cor para transparente usa a cor atual nas duas extremidades e
zera o alfa da última. Inverter gradiente troca o sentido da transição.

O painel usa uma amostra nativa sobre fundo quadriculado. O canvas mostra
a prévia na camada ativa, com seleção, opacidade e bloqueio de alfa.
Arrastar para fora limita o ponto final à borda. Cancelar ou soltar sem
deslocamento mantém a obra. Uma aplicação cria uma etapa de histórico.
O teste --native-smoke compara os pixels de prévia e confirmação nas
15 combinações de formato e repetição e verifica os controles do painel.

### Réguas de desenho no canvas (A01)

Em Régua, escolha a guia ativa. Reta traça uma paralela pelo ponto inicial.
Circular e Elíptica seguem o contorno da guia selecionada, incluindo sua
rotação e os dois raios da elipse. Radial usa a linha que passa pelo centro
e pelo ponto inicial. Arraste as alças para posicionar a guia antes de pintar.

A guia é fixada no início do gesto para Pincel, Borracha, Borrar e Desfoque.
As curvas interpolam arcos entre amostras de pressão e tempo. A seleção
continua limitando a edição. A régua tem prioridade sobre o reconhecimento
automático de formas, e as formas explícitas conservam os próprios controles.
Desativada libera o próximo gesto. Réguas de simetria têm controles separados.

O teste --native-smoke seleciona as quatro réguas pelo painel, compara
pixels da prévia e da confirmação, verifica cancelamento, histórico e
borracha com seleção e testa Borrar e Desfoque com a guia reta.

### Simetria de traço (A01)

Em Régua → Régua de simetria, Espelho reflete pelo eixo azul, Rotação
repete o gesto em N direções e Caleidoscópio acrescenta o reflexo em
cada divisão. O centro e os eixos são capturados ao iniciar o traço.
A fase desloca o eixo do espelho e os eixos do caleidoscópio. Na rotação
pura, a fase só gira as guias, mantendo o ângulo relativo das cópias.

Pincel à mão livre, Borracha, Borrar e Desfoque compartilham a seleção e
um passo de histórico por gesto. Podem usar uma régua normal junto com
a simetria. O teste --native-smoke verifica o painel, as cópias,
a prévia, o cancelamento, a seleção, o histórico e a desativação.

### Matriz e Matriz perspectiva (A01)

Em Régua → Régua de simetria, escolha Matriz e ajuste X e Y entre 1 e 10.
Arraste a guia, gire-a ou deforme os cantos. Comece em qualquer célula
para repetir o gesto nas demais. Com **Bloquear guia de matriz**, as
alças ficam ocultas e o gesto deve começar na célula laranja. A célula
de origem permanece fixa até soltar a caneta, mesmo ao cruzar uma linha.

Na Matriz perspectiva escolha a posição inicial de 1, 2 ou 3 pontos.
A frente usa X e Z, o lado usa Y e Z e o topo usa X e Y. Fase desloca
o plano ativo em direção à face oposta ou para fora do volume. Só o
plano ativo recebe cópias. A projeção usa a mesma grade do canvas.

Pincel livre, Borracha, Borrar e Desfoque usam uma única ação de histórico.
A direção da ponta e sua escala local acompanham a projeção. A escala do
raio é limitada entre 0,125 e 4 para evitar extremos junto à fuga.
O --native-smoke compara prévia e pixels, testa seleção, bloqueio, rotação,
cantos, faces, fase, cancelamento e histórico. Capturas em grid-*.png.

### Formas com réguas de simetria (A01, A02)

Ative Espelho, Rotação, Caleidoscópio, Matriz ou Matriz perspectiva e
escolha uma forma. A prévia mostra todos os contornos. Edite os pontos
da forma de origem e confirme o gesto para criar as cópias. Esc cancela
o conjunto. Um passo de desfazer remove a operação inteira.

Com formas editáveis, cada cópia é um objeto independente. A original
permanece selecionada. Em perspectiva os nós e as alças são projetados
individualmente, com largura vetorial constante. A camada aceita até
128 partes vetoriais. Se o conjunto não couber, nada é inserido.
Com seleção, borracha ou contorno de pincel, o resultado segue o caminho
raster, incluindo preenchimento independente. A detecção automática
de formas permanece desligada durante um traço livre com simetria.

O teste --native-smoke compara preenchimentos e contornos, borracha com
seleção, histórico, nós e alças de Bézier, gravação e leitura dos objetos
e contagem de cópias nas cinco réguas. Capturas em shape-copies-*.png.

### Intervalo de cores e Expandir / contrair

Em Seleção → Intervalo de cores, escolha até cinco pontos e arraste para
reposicionar. Tolerância controla a diferença de cor e alfa. Alcance
limita o raio de cada ponto em pixels da obra, com zero para alcance
ilimitado. Definir substitui a máscara, Adicionar usa a maior cobertura e
Subtrair reduz a cobertura proporcionalmente. Mostrar seleção altera só
a visualização. A amostragem usa a composição visível capturada ao abrir.

Expandir / contrair mede a distância euclidiana até a borda da máscara
(limiar de 50%). Valores negativos contraem. O exterior da obra conta como
área não selecionada. Antisserrilhamento suaviza a faixa de transição.
Restaurar zera os ajustes e recupera a máscara sem alterar sua cobertura.
Cada pixel da máscara corresponde a um pixel da obra.

O adaptador SelectionMasks calcula as coberturas Alpha8 usadas pela ponte
nativa. Aplicar recalcula com os controles atuais e cria uma etapa no
histórico se houver mudança. Cancelar descarta a prévia. O --native-smoke
verifica amostras, operadores, distância, bordas, prévia, histórico e
preenchimento nativo recortado pela seleção.

### Conta-gotas e localização de camada (C02)

Em Conta-gotas, Tela considera as camadas visíveis, opacidade, mistura,
recorte e o fundo da obra. Camada atual amostra o conteúdo da camada
ativa com sua opacidade, antes da mistura e do recorte. A lupa mostra
9 × 9 pixels da obra, sem a grade, as guias ou o xadrez de transparência.

A ponte monta a região sob o cursor com ColorProbe. Ao soltar, lê o
centro por Document::sampleColor em um documento temporário, sem tocar
nas camadas, na seleção ou no histórico de pintura. Um centro totalmente
transparente mantém a cor anterior. Esc cancela. A pipeta rápida do
pincel e a janela de referência usam o mesmo caminho.

Com a preferência de seleção por conteúdo ligada, Alt+Shift+clique com
o pincel permite localizar a camada visível no ponto sem trocar a cor.
A busca respeita o alfa da base de recorte. Textos e quadros desenhados
como sobreposição participam da cor da tela e não geram uma camada
raster própria. O teste --native-smoke inclui a lupa, os dois modos,
cancelamento, opacidade, multiplicação, recorte, bordas e captura rápida.

### Materiais e opções de camada (A02)

O adaptador compartilha a geometria de materiais entre a prévia, a
exportação e a rasterização. A inserção mantém a imagem original e as
alças de transformação. Em Camadas → Mais opções, use os comandos abaixo
em camadas raster, materiais ou formas vetoriais, conforme indicado.

- Rasterizar converte o material ou as formas da camada inteira em pixels
  no tamanho da obra. Preserva a opacidade, a mesclagem e a seleção. A
  conversão exige camada desbloqueada, sem bloqueio alfa, até 16384 por
  eixo e 64 milhões de pixels e dentro do orçamento raster. Desfazer restaura os objetos.
- Selecionar pixels opacos usa a cobertura do conteúdo antes da opacidade
  global. A seleção mantém o alfa parcial das bordas.
- Exportar camada em PNG salva apenas a camada ativa, com sua opacidade
  e fundo transparente, sem incorporar camadas inferiores ou a seleção.
- Branco para transparência exige pixels raster e respeita a seleção e os
  bloqueios. Cor retira o componente branco preservando a aparência sobre
  papel branco. Cinza gera tinta preta com alfa conforme a luminosidade.

O teste --native-smoke verifica a inserção em perspectiva, o arquivo PNG
reaberto, seleção, bloqueios, conversão de materiais e formas, os dois
modos de remoção do branco e a recuperação dos objetos pelo histórico.

### Tela, materiais repetidos e resolução de impressão

Tamanho da tela, Recortar, Redimensionar, Girar e Espelhar compartilham
o mapeamento de camadas e seleção do adaptador CanvasGeometry. As imagens
e a máscara são preparadas antes da troca de dimensões. Vizinho mais
próximo mantém blocos de pixels, Média de cores suaviza os eixos reduzidos
e Bilinear interpola a imagem. A máscara acompanha as dimensões finais da obra.

Desmarcar Manter proporção permite esticar uma textura repetida, mesmo
girada. O material mantém sua imagem original, a repetição e as alças.
A base de transformação adicional fica no projeto. Projetos anteriores
usam a base identidade. A resolução em DPI também é salva e recuperada
pelo histórico, com padrão de 300 quando ausente. O PNG da camada recebe
a mesma resolução da obra. A restrição de dimensões fixas das animações
continua em vigor.

O --native-smoke aciona o painel, verifica as posições da textura, as
camadas e a seleção, relê o projeto e o PNG e testa desfazer e refazer.

### Galeria local, recuperação e camadas de texto e quadros

A galeria v2 grava o índice gallery.json, o índice anterior gallery.json.bak
e as obras individuais em gallery.json.works. Para copiar a galeria,
inclua os índices e a pasta de obras. A migração preserva o índice v1 em
gallery.json.legacy. Uma segunda instância não pode gravar simultaneamente.

As gravações passam por um arquivo temporário e uma leitura de verificação.
A galeria guarda a versão anterior distinta de cada obra no campo previous.
O índice só é substituído após preparar todos os arquivos. A galeria procura
primeiro o conteúdo atual, depois a versão anterior da própria obra e as
referências válidas no índice de segurança. Assim, editar outras obras não
descarta a última versão recuperável de um desenho.

Se uma obra não tiver cópia válida, a galeria preserva o arquivo e a
referência, sinaliza o item como indisponível e deixa as demais obras
acessíveis. Um índice danificado é preservado em gallery.json.damaged-…
e o programa tenta o índice anterior. Se os dois índices falharem, a
gravação é bloqueada. A recuperação pode perder edições posteriores à
última cópia íntegra. Descartar alterações ao sair exige decisão explícita.

A inicialização valida uma obra por vez e mantém miniaturas de até 144 px
e informações básicas. Abrir, duplicar ou exportar recarrega o conteúdo
sob demanda. Após salvar, a galeria libera as camadas, máscaras e quadros
das obras fechadas. Falhas de gravação preservam a edição em memória.
O histórico de desfazer continua restrito à sessão de edição.

Projetos com mais de 128 MiB de imagens decodificadas usam o contêiner
PAINTA01 de até 1 GiB. Os PNGs ficam dentro do próprio .paintproj e são
lidos individualmente. Versões anteriores do Paint não leem esse formato.
Obras menores continuam em JSON. Permanecem os limites de 512 MiB para
camadas raster e máscaras de ajuste e de 512 MiB para quadros de animação.
A leitura de materiais sem imagem ou sem camada válida falha explicitamente.

Nas animações, o orçamento soma as imagens de todas as faixas de desenho,
inclusive seleções, máscaras e materiais. Cópias contam separadamente porque
voltam a ocupar buffers distintos ao reabrir. A pintura verifica o espaço
antes de criar uma camada de pixels. Se uma operação composta ultrapassar
o limite, o editor restaura o último quadro aceito e avisa o artista.
O limite cobre os dados editáveis. Miniaturas, histórico, renderização
e buffers temporários também consomem RAM. O cache de reprodução retém
até 24 imagens e 32 MiB. A verificação da gravação e a leitura inicial da
galeria descartam os pixels de cada quadro antes de validar o próximo.

As réguas comuns e de simetria, a grade e as guias de mangá acompanham
cada obra ou quadro nas duas formas de .paintproj e na galeria. Mudar
apenas essas configurações agenda o salvamento sem criar uma etapa no
histórico do desenho. A verificação periódica evita gravar de novo uma
obra sem alterações pendentes. Projetos antigos sem guias abrem com os
valores padrão. As guias permanecem fora dos pixels exportados.

Texto e Divisor de quadros usam o ID da camada vetorial ou de texto ativa.
Em uma camada raster criam uma camada vetorial acima. Para editar, escolha
a camada correspondente. Ocultar, mudar a opacidade, ordenar, duplicar,
limpar, excluir, exportar PNG e rasterizar respeitam esse vínculo. Projetos
antigos com objetos sem camada recebem uma camada vetorial no topo ao abrir.
No Paint, o recorte por quadro é opcional e acompanha os vértices.

O teste --native-smoke usa uma pasta temporária para testar migração,
concorrência, falha de gravação, corrupção de uma obra e recuperação. Testa
também independência de cópias, opacidade, bloqueio e histórico de vetores.

### Pastas e ajustes não destrutivos

Em Camadas, use Adicionar camada especial para criar uma pasta. Com a pasta
selecionada, as novas camadas entram nela. Arraste a alça sobre a pasta ou
use Mais opções → Mover para pasta. Sair da pasta sobe um nível. A seta da
pasta recolhe os itens sem alterar o desenho. Subir e Descer reordenam
irmãos. Duplicar uma pasta copia a árvore com novos IDs. Excluir a pasta
desagrupa os filhos e remove os efeitos de composição da própria pasta.
A hierarquia aceita até 32 níveis e rejeita ciclos e referências inválidas.

Cada pasta é composta separadamente antes de receber opacidade, recorte
e mesclagem. Camada de ajuste afeta o resultado abaixo dela no mesmo nível.
Use o botão de ajuste para criar ou reabrir o editor. A prévia usa uma
cópia temporária da obra. Cancelar não grava mudanças. A intensidade
corresponde à opacidade. Inverter cores, Escala de cinza, Preto e branco,
Posterizar, Gaussiano, Mosaico e Nitidez usam o adaptador nativo.
O seletor Todos inclui ainda os outros 69 efeitos do catálogo raster,
agrupados nas mesmas dez categorias. Use Redefinir para voltar aos
valores iniciais do filtro e à intensidade de 100%. Inverter cores aceita
RGB ou um canal individual. Preto e branco aceita limiar ou difusão de
erro. Nitidez aceita raios até 200 px. Para canais individuais, difusão e
raios acima de 50 px, a composição usa o mesmo algoritmo local do painel
raster. A opacidade da camada controla a intensidade.

Cada camada guarda o ID estável do efeito e os parâmetros em effectOptions,
incluindo cores ARGB, pontos de curva e conteúdo de QR. A composição usa
apenas a projeção temporária e interpola também o alfa pela intensidade.
Ao criar um ajuste com seleção ativa, Área começa em Seleção atual.
Aplique para guardar uma cópia independente da seleção na camada. Uma
seleção vazia protege todos os pixels. Sem máscara aplica no nível inteiro.
Ao reabrir, use Máscara salva, Seleção atual ou Sem máscara. Inverter
troca áreas protegidas e afetadas. Cancelar preserva a máscara anterior.
No menu Mais opções da camada, Carregar máscara como seleção permite
retocá-la com as ferramentas de seleção. Depois reabra o ajuste e escolha
Seleção atual para substituir a máscara. O histórico registra a troca.

A miniatura da máscara mostra em branco as regiões afetadas, em preto as
protegidas e em cinza as transições suaves. A cobertura é salva em PNG
de 8 bits no campo opcional effectMask, com a resolução da seleção. Ela acompanha as transformações do canvas.
Projetos antigos sem o campo continuam com o efeito na área inteira.
Miniaturas são aproximações em escala reduzida. Se um recorte impedir o encaixe de um QR ou de uma tabela,
o ajuste fica sem efeito até que caiba novamente. Reabra o ajuste para
ver o aviso e editar as configurações.
Projetos antigos carregam camadas sem pai na raiz e ajustes sem parâmetros
ficam inativos até a primeira configuração.

O teste --native-smoke verifica o editor, aplicação, cancelamento, isolamento
da pasta, atualização ao repintar a origem, histórico, reabertura, duplicação,
bloqueio, recolhimento e desagrupamento. Também percorre os 69 efeitos
adicionais, serializa e reabre cada projeto, compara a imagem composta
e confere se ocultar a camada recupera os pixels de origem.

### Catálogo raster completo

O painel Efeitos e filtros oferece 76 entradas além de Original. Sete
usam os filtros registrados no Krita. As outras 69 e três variantes
(inversão por canal, difusão de erro e nitidez de raio grande) usam
algoritmos locais em adapter/src/CatalogFilter.cpp. A interface traduz os
nomes para tipos em NativeEffects.h. A transferência do resultado usa COPY
no dispositivo temporário do Krita, incluindo transparência, seleção e
bloqueio alfa. Confirmar grava pixels na camada raster ativa. Cancelar
descarta a prévia. Para manter a edição reversível após salvar, crie
uma camada de ajuste no painel Camadas.

Os efeitos artísticos são aproximações locais. Aquarela simula manchas
e granulação. Remover fundo compara cores dos cantos e percorre regiões
conectadas à borda. Não faz segmentação semântica. Chuva desenha no
quadro atual. Código QR usa texto UTF-8 em modo byte, versões 1 a 5,
correção L, M ou H, margem de quatro módulos e tamanho limitado à camada.
Use bom contraste e confira a leitura após exportar. A capacidade máxima
é de 106 bytes ASCII em L, menor com ECI ou correção mais alta.

O processamento síncrono usa a resolução raster até 64 milhões de pixels e 16384 por lado.
Efeitos com muitas amostras podem demorar em obras grandes. O teste
--native-smoke percorre o catálogo do painel, verifica alterações na
prévia sem mudar a origem, cancela, aplica um ajuste de brilho com seleção,
testa histórico e proteção alfa e gera filter-catalog.png.

### Retícula por camada

Em Camadas, selecione uma camada raster, vetorial, de texto ou uma pasta e
clique em Retícula abaixo da prévia. Escolha pontos, quadrados, linhas ou
linhas cruzadas. A faixa sob a imagem mostra o padrão em tamanho real
sobre uma escala de cinza, mesmo quando a camada está vazia.

- Ajuste densidade, espaçamento de 3 a 160 px e ângulo de −180° a 180°.
- Escolha tinta fixa ou a cor da camada. Variar densidade pela luminosidade
  concentra a tinta nas áreas escuras. Os espaços ficam transparentes ou
  brancos, respeitando o alfa da origem.
- Aplicar mantém a origem editável. Editar retícula permite alterar ou
  remover o efeito. Cancelar descarta a prévia. As configurações acompanham
  a duplicação e ficam no campo opcional screenTone de cada camada.
- A retícula afeta a camada inteira. Para limitar o desenho, pinte com
  seleção ou use recorte. Em pastas, o efeito atua sobre a composição
  dos filhos. A grade fica ancorada na origem da tela em pixels, sem
  conversão para linhas por polegada.
- Rasterizar incorpora o padrão aos pixels. Remova ou rasterize a retícula
  antes de mesclar duas camadas raster. Exportar PNG inclui o efeito.

O adaptador calcula a cobertura em ScreenTone.h. Ao reduzir a visualização,
a prévia aproxima pontos menores que dois pixels pela cobertura média
para reduzir interferências. Verifique a arte a 100% para conferir os traços.
Os testes screen_tone e --native-smoke cobrem o processamento e o painel,
o histórico, o conta-gotas, a exportação, a reabertura e a edição da origem.
As capturas screentone-editor.png e screentone-layers-*.png ficam nos
artefatos de validação do Windows.

### Recorte vinculado aos quadros no Paint

Em Quadros → Selecionar, toque em um quadro da camada vetorial ativa ou
arraste sobre vários. Escolha uma camada raster visível e desbloqueada ou
Nova camada sob os quadros. Recortar e pintar volta ao pincel. A nova camada
fica na mesma pasta, logo abaixo das bordas. Se o preenchimento do quadro
for opaco, diminua sua opacidade para ver a pintura sob ele.

A camada mostra a união dos interiores. Mover um vértice atualiza o recorte.
Dividir um quadro mantém o vínculo nas duas partes e oculta a pintura no
intervalo. A máscara permanece mesmo ao ocultar a borda. O efeito limita a
exibição e a exportação. Os traços completos permanecem no raster, inclusive
fora dos limites. Para restringir também os pixels pintados, use Selecionar
interior antes de pintar. Esse comando substitui a seleção e não acompanha
mudanças futuras no quadro.

Em Camadas → Mais opções, Editar quadros vinculados volta à camada de
origem. Remover recorte dos quadros revela os pixels originais. Excluir
o último quadro vinculado, limpar a camada das bordas ou rasterizá-la
também libera o recorte. Para tornar o recorte definitivo, use Rasterizar
na camada de pintura. Desfazer recupera o vínculo.

Cada camada de pintura pode usar vários quadros de uma mesma camada
vetorial. Trocar recorte substitui o conjunto anterior. Camadas de material
precisam ser rasterizadas antes. A duplicação de uma pasta remapeia os
vínculos internos. O arquivo .paintproj registra os IDs no campo opcional
clippedLayers. Projetos anteriores continuam sem recorte.

Os testes panel_mask e --native-smoke verificam contornos sobrepostos,
seleção nativa, pintura, divisão, edição de vértices, conta-gotas, PNG,
reabertura, histórico, cópia e rasterização. As capturas de validação são
panel-mask-controls.png e panel-mask-canvas.png.

### Largura da caixa de texto no Paint (X02)

Em **Texto → Tamanho**, digite a largura em pixels ou arraste a alça no
meio de uma lateral. O lado oposto fica fixo e a altura acompanha as linhas.
Esc durante o arraste cancela a mudança. A alça do canto continua alterando
a escala. **Livre** retira a quebra automática e conserva os parágrafos.

Cada texto guarda a largura local em `wrapWidth` no .paintproj. Zero ou
campo ausente mantém a apresentação antiga. O adaptador usa QTextLayout
para quebrar por palavra e separar palavras longas entre grafemas. Apenas a
projeção recebe as quebras. A escrita vertical ignora a largura até voltar à
horizontal. As métricas da fonte instalada podem variar entre máquinas.
O fundo nativo segue a área do texto. Nos casos acima dos limites nativos
(como mais de 256 linhas), o Paint mantém sua prévia alternativa.

Os testes `text_flow` e `--native-smoke` cobrem a separação de grafemas,
parágrafos, alças com rotação, cancelamento, histórico, PNG e compatibilidade
com textos antigos. Capturas em `text-box-controls.png` e `text-box-canvas.png`.
No Divisor de quadros, a escolha da camada ocupa uma linha própria acima
das ações de recorte para acomodar o nome da opção inicial.

### Altura e ordem das colunas no Paint (X02)

Em **Texto**, marque **Escrita vertical** e escolha se a próxima coluna
aparece à esquerda ou à direita. O alinhamento passa a usar **Topo**,
**Centro** e **Base**. Em **Tamanho**, ajuste **Altura da caixa** em pixels.
Na tela, arraste a alça superior ou inferior, inclusive em caixas giradas.
Esc cancela o arraste. **Livre** remove o limite apenas da orientação ativa.

A projeção distribui as palavras em colunas. Quando uma palavra não cabe,
a divisão respeita os grafemas, mantendo letras e acentos juntos. A altura
usa a métrica da fonte e o espaçamento. Glifos individuais podem exceder
uma caixa menor que um caractere. As quebras manuais continuam no texto.
O projeto .paintproj guarda a altura em `wrapHeight` e a direção em
`columnsLTR` por objeto, separadas de `wrapWidth`. Sem esses campos, a
altura é livre e as colunas avançam para a esquerda, como antes.

Os testes `vertical_flow` e `--native-smoke` exercitam a orientação,
os dois sentidos, o ajuste pela tela, Esc, desfazer/refazer, o PNG da
camada e a reabertura. As capturas são `vertical-writing.png`,
`vertical-controls.png` e `vertical-canvas.png`.

### Formatação de trechos no Paint (X02)

Em **Texto**, selecione uma palavra ou parte do conteúdo no campo de edição.
Os botões **Negrito**, **Itálico** e **Cor** afetam somente a seleção.
**Limpar estilo** restaura a aparência geral do objeto no trecho selecionado.
Alterar a cor de base na aba **Estilo** preserva as cores explícitas.

O .paintproj guarda os intervalos UTF-16 em `spans` por objeto. Projetos
anteriores sem o campo continuam legíveis. A camada C++ remapeia os
intervalos nas quebras horizontais e verticais antes de criar a projeção
vetorial. Os campos sem alteração individual acompanham o estilo do objeto.

O teste `span_flow` cobre espaços, linhas vazias e caracteres suplementares.
O `--native-smoke` verifica o editor, cancelamento da cor, inserção de texto,
histórico, reabertura, rejeição de intervalos inválidos e exportação de PNG.
Capturas em `span-controls.png` e `span-canvas.png`.

### Fonte, tamanho e contorno por trecho (X02)

Selecione o texto no campo de edição e abra **Fonte, tamanho e contorno do
trecho**. A prévia usa a primeira letra da seleção como referência de estilo.
Ao aplicar, apenas os campos alterados mudam, inclusive quando a seleção
contém mais de um estilo. **Cancelar** descarta a edição. **Do texto**
restaura a propriedade do objeto. A espessura de 0 px desativa o contorno
da seleção e **Limpar estilo** remove todas as substituições do trecho.

Os tamanhos aceitam de 1 a 512 px e os contornos de 0 a 64 px. O campo
de digitação mantém tamanho legível. A prévia do diálogo adapta a escala
ao espaço disponível e a tela mostra o resultado aplicado. O nome da
fonte é salvo no .paintproj e no .rebuild. A fonte precisa estar disponível
no computador para manter as mesmas métricas. Versões antigas do Paint
podem ignorar as novas propriedades ao abrir e salvar uma obra.

O teste extended_spans verifica os pixels nativos, arquivo .rebuild v9,
intervalos divididos e rejeição de dados inválidos. O --native-smoke cobre
o diálogo, seleção mista, histórico, cancelamento, fluxo horizontal e vertical,
reabertura do .paintproj e exportação PNG. Capturas em span-details.png e
span-details-canvas.png.

### Reconhecimento de lacunas na Varinha e no Balde (S01, B01)

Nos ajustes de cada ferramenta, ative **Reconhecimento de lacunas** e
escolha um raio de 1 a 32 px. O valor inicial é 2 px. A configuração é
independente por ferramenta e acompanha as preferências de salvar ajustes.
A Varinha só usa esse controle com **Seleção contínua**. O Balde usa o
raio ao preencher ou apagar uma região por toque, inclusive com arraste
contínuo. Os dois modos por contorno desenhado mantêm o polígono original.

O adaptador usa o fechamento nativo na busca da região, sem desenhar
sobre a abertura. Nos modos de opacidade e áreas não pintadas, recupera a
cobertura suave após a busca. A expansão continua sendo aplicada à máscara
resultante. O raio é medido em pixels da obra, com mínimo de um quando ativo. O fechamento
depende da geometria da linha. No editor independente, 0 desliga o recurso.

O teste native_gaps cobre a seleção e o preenchimento nativos, referência
mesclada, transparência e histórico. O --native-smoke aciona os dois
painéis e toca na tela. Capturas em gap-wand.png, gap-bucket.png e
gap-canvas.png.

### Pincel e borracha na camada de seleção (S02)

Em **Camadas**, toque em **Camada de seleção**. Use o pincel para acrescentar
áreas à máscara azul e a borracha para retirar cobertura. Volte a uma camada
da obra para pintar dentro da seleção. Ao apagar a última área selecionada,
a seleção é desativada.

O Paint usa a ponta e o perfil da ferramenta, incluindo tamanho, opacidade,
textura, curva de pressão, estabilização e afinamento. Somente a cobertura
da ponta modifica a máscara. A cor da tinta e a mistura de pigmentos não
entram no cálculo. A máscara mantém a resolução da obra.

O arraste atualiza a prévia localmente. Ao soltar, a camada C++ compõe
o traço em um documento auxiliar com paintRegion e devolve a cobertura
alfa. O histórico e o salvamento recebem a máscara confirmada. Esc, perda
de foco e troca de ferramenta descartam a prévia. Pincel com opacidade
zero e borracha sem seleção não criam uma máscara.

O teste selection_brush verifica cobertura parcial, sobreposição, remoção
e o uso da máscara na pintura. O --native-smoke aciona o botão da camada e
simula eventos de caneta, compara a prévia com a pintura, testa cancelamento,
histórico e leitura do projeto e registra selection-brush.png.

### Formas do Laço e interseção (S01)

No Paint, escolha **Laço** e toque novamente no ícone ou abra **Forma do
laço** na barra contextual. O modo inicial é **Livre**. Arraste para
selecionar por **Retângulo** ou **Elipse**. Segure Shift para obter um
quadrado ou círculo. Em **Polígono**, clique nos vértices e feche no
primeiro ponto, com Enter ou duplo clique. Backspace retira o último
vértice. Esc cancela o contorno em andamento e preserva a seleção anterior.

**Intersectar** mantém só a área comum das máscaras. Também está disponível
na barra da Varinha e na prévia de Intervalo de cores. Uma interseção vazia
mantém a edição de pixels bloqueada até alterar ou remover a seleção.
O comando de inversão usa a seleção nativa limitada à obra.

**Desvanecer** aceita de 0 a 64 px. O antisserrilhado é aplicado em
contornos livres, polígonos e elipses quando o desvanecimento está zerado.
O projeto guarda
a máscara confirmada. Os vértices temporários existem só durante o gesto.

O teste selection_outlines verifica recorte, geometria, inversão e máscaras
suaves. O --native-smoke usa os controles e o canvas, testa histórico,
cancelamento, interseção com a Varinha e com a seleção por cor e leitura do
projeto. Capturas em lasso-shapes.png, lasso-polygon.png e lasso-intersection.png.

### Resolução da pintura e da seleção (P02, S01, S02)

O Paint usa até 64 milhões de pixels e 16384 px por eixo nas ilustrações.
Uma tela de 8000 × 8000 aceita pinceladas e seleções de um pixel.
O zoom e o tamanho das miniaturas não alteram a resolução de edição.
A criação e o redimensionamento recusam dimensões acima desse orçamento.
Obras antigas maiores podem ser abertas para recorte ou redução.

Camadas antigas com menos pixels são ampliadas ao preparar a edição.
Cancelar preserva a camada anterior. A interpolação não recupera detalhes
perdidos. A seleção antiga é ampliada ao ativar a obra. As máscaras de
ajuste novas conservam a cobertura em Alpha8 na resolução da obra.
Continuam os limites de 512 MiB para camadas raster e máscaras de ajuste
e de 256 MiB para o JSON de cada obra. O histórico contabiliza até
256 MiB adicionais em até 32 estados, deduplicando imagens compartilhadas.
Operações grandes usam memória temporária adicional.

O teste full_resolution cobre uma tela de 16384 × 16, recorte e migração.
No Windows, --native-smoke verifica uma seleção de um pixel em 8000 × 8000,
pintura nativa, desfazer/refazer, leitura de .paintproj e PNG exportado.

## Limites de edição e gravação por obra

A galeria aceita 10.000 itens, incluindo pastas e lixeira. O título mostra as vagas
restantes quando há menos de 100. A dica do título informa a contagem a qualquer
momento. Um lote arrastado que excede a capacidade é recusado antes da importação.
Com a galeria cheia, **Lixeira → Liberar vaga** pede confirmação. Uma pasta precisa
estar vazia. Para retirar uma obra é necessário concluir a exportação de uma cópia
editável verificada. Cancelar mantém o item.

Cada tela ou quadro de animação aceita até 2.048 camadas, 4.096 formas e 262.144
nós. Duplicar uma pasta inclui seus descendentes no cálculo. O limite do texto
é de 100.000 unidades UTF-16 por objeto. Uma colagem que exceda esse limite é
recusada por inteiro. Use **Adicionar texto** para dividir o conteúdo manualmente.
A borda de quadrinhos aceita de 0 a 16.384 px por entrada numérica, transformação
e leitura. O controle deslizante começa com uma faixa curta para ajustes finos.

Ao salvar, cada obra passa pela leitura de verificação antes da publicação do
índice. Uma falha individual preserva a versão anterior em disco e mantém a
edição em memória. Uma obra nova com falha ainda não tem cópia em disco. A
galeria sinaliza **Não salva** e oferece **Tentar salvar novamente** e
**Exportar projeto**. Se o índice falhar, todas as alterações permanecem pendentes.
Fechar descartando alterações ou interromper o processo pode perder as edições
pendentes. Resolva o aviso antes de sair.
