# Ibis-Rebuild-Windows — nova fundação

Projeto independente de pintura digital para Windows 10/11, construído sobre o
Krita, com foco em acesso direto às operações de pintura e ilustração. A nova
interface deve ter identidade própria. Não usa componentes proprietários de
outro editor nem tenta reproduzir sua aparência exata.

## Estado desta etapa

- Núcleo original do Krita em `upstream/krita`, com referência de origem fixada no commit
  `bd6e8d061d2f0388c5b10278786cf0fe62e3135f`, tag `v6.0.4.1`.
  Esta fonte produz Krita 5.3.4.1 com Qt5 ou 6.0.4.1 com Qt6.
- Primeira interface: menu **Studio** e barra **Quick drawing**, ligados
  a uma camada de adaptação C++/Qt que encaminha comandos para as ações
  nativas do Krita. Não há outro motor de desenho nem botões simulados.
  Os menus originais permanecem disponíveis.
- 48 comandos Studio com nomes estáveis, respeito ao estado das ações
  nativas e ao contexto de documento/camada. Inserir texto e editar texto
  existente são comandos distintos; ambos preservam o motor SVG do Krita.
- Botões de editar e transformar texto no painel de camadas, menu contextual,
  barra rápida e painel de formatação. Mantêm o objeto já selecionado ou
  oferecem uma lista quando há vários sem seleção. A transformação usa a
  ferramenta vetorial nativa para mover, girar e redimensionar.
- CI valida a integração nativa e compila um pacote de desenvolvimento para MSYS2 CLANG64
  (Qt6). Não é ainda um instalador portátil ou uma versão final.
- Os fluxos completos de texto, pressão, camadas e filtros ainda precisam de
  homologação interativa no Windows.

O projeto Lua/LÖVE antigo foi preservado integralmente na branch
[`archive/legacy-20261223`](https://github.com/SrTristeSad/Ibis-Rebuild-Windows/tree/archive/legacy-20261223).
A `main` não depende mais daquele motor.

## Obter a fonte

```bash
git clone https://github.com/SrTristeSad/Ibis-Rebuild-Windows.git
cd Ibis-Rebuild-Windows
bash scripts/prepare-source.sh
```

Durante a migração única, o workflow **Import pinned Krita source** substitui
o submódulo do Krita por uma árvore normal com a fonte completa da revisão
fixada em `UPSTREAM.lock`, incluindo a adaptação Studio já publicada. O processo
verifica a revisão e os testes antes de criar um commit novo na `main`, sem
reescrever o histórico.

Depois da importação, `upstream/krita/` contém arquivos C++/Qt, recursos, testes
e licenças do próprio Krita, diretamente versionados aqui.
`git ls-tree HEAD -- upstream/krita` deve mostrar o modo `040000 tree` (não
`160000 commit`). O script de preparação apenas verifica a presença da fonte,
sem buscar submódulos, reaplicar patches ou descartar mudanças.
A pasta `patches/` é preservada como registro da adaptação até a importação;
novas modificações podem ser feitas diretamente em `upstream/krita/`.

Enquanto a importação não terminar, os scripts continuam compatíveis com o
submódulo anterior. Para acompanhar, abra a aba Actions.

## Compilar

No Windows, a CI usa a receita pública do MSYS2 fixada no commit
`f90165f34bf6c68090d3c3e779b5d28372ae1050`, que verifica os hashes do
tarball da mesma versão e das correções específicas para Windows. O script
gera um arquivo de fonte a partir da árvore versionada no commit local (já com
Studio), preserva os patches de compatibilidade do MSYS2 e compila essa fonte.
Faça commit das alterações locais antes de compilar. Em uma instalação descartável
MSYS2 CLANG64 com pacote base-devel, curl, git, CMake e Ninja:

```bash
bash scripts/build-msys2.sh
```

A instalação de dependências pode consumir muitos GB e levar horas. O pacote
em `artifacts/` é para MSYS2 CLANG64 (não um EXE independente). O script
instala o pacote no ambiente de desenvolvimento e verifica o executável; não
o execute em uma instalação MSYS2 que contenha obras ou outro Krita em uso.
A aplicação gráfica ainda deve ser testada em uma sessão Windows real.
Também é possível compilar as fontes preparadas com o
[ambiente de desenvolvimento oficial do Krita](https://docs.krita.org/en/untranslatable_pages/building_krita.html)
em Qt5, se desejado; esse perfil ainda não é validado pela CI.

## Desenvolvimento

Veja [arquitetura do adaptador](docs/ADAPTER.md) e
[fluxos e critérios de aceite](docs/WORKFLOWS.md). O objetivo não é
igualdade de pixels com outro aplicativo, mas praticidade operacional,
edição não destrutiva e continuidade do formato nativo .kra.

## Licenciamento e atribuição

Krita é um projeto KDE independente, licenciado como um todo sob GPLv3.
A árvore importada conserva os avisos, autores e licenças dos arquivos originais.
Os patches e scripts acrescentados nesta etapa são oferecidos sob GPL-3.0-only;
mudanças em arquivos originais mantêm as licenças aplicáveis. Para distribuir
binários, inclua as licenças e disponibilize a fonte correspondente completa
(incluindo a versão exata, patches e scripts de compilação).

- [Código upstream](https://invent.kde.org/graphics/krita)
- [Licença do Krita no commit fixado](https://github.com/KDE/krita/blob/bd6e8d061d2f0388c5b10278786cf0fe62e3135f/COPYING)
- [Histórico de releases](https://krita.org/en/release-history/)

O painel de propriedades de texto também oferece formatação rápida (fonte,
tamanho, cor, contorno vetorial e alinhamento), mantendo o painel avançado
nativo acessível. Consulte [os critérios de teste](docs/WORKFLOWS.md).

O painel de camadas identifica automaticamente objetos vetoriais de texto
(T) ou texto com outras formas (T+), mantém miniaturas reais, oferece três
tamanhos rápidos e acesso contextual à edição e às propriedades.


O painel nativo de presets oferece **Brush Panel** na barra rápida: seleção
por miniatura, filtro Todos/Favoritos e estrela para o preset atual,
tamanho em pixels, opacidade e alternância explícita Pincel/Borracha.
Os favoritos são as etiquetas do Krita e a borracha usa o modo nativo E.

O **Color Panel** complementa o seletor avançado nativo com acesso ao
histórico de cores, conta-gotas, preenchimento e uma paleta KPL global
de favoritos. A estrela de pincéis e a paleta de cores são recursos
diferentes, ambos gerenciados pelo Krita.

A barra **Quick selection** reúne seleções geométricas e por cor, inverter,
deselecionar, transformação de pixels selecionados e acesso ao docker
Tool Options e à barra contextual de seleção nativa. O menu Studio oferece
também seleção poligonal, cores semelhantes, restaurar seleção, aumentar,
reduzir, suavizar bordas e exibir/ocultar a seleção.

O menu **Filters and effects** reúne seis efeitos comuns, a galeria nativa
e ações de repetir/reajustar. O diálogo de filtro possui intensidade de
0 a 100%, prévia cancelável no canvas e parâmetros específicos de cada
efeito. Intensidade parcial usa o COPY nativo; a máscara de filtro
continua disponível a 100%.

O painel **Layers** agora oferece dez modos de mesclagem comuns com
acesso à lista completa em All, opacidade nativa e atalhos 0/25/50/75/100%,
Alpha lock, Clip (herança alfa) e Clip group (grupo de recorte nativo).
Todos os comandos usam o histórico nativo e conservam o formato .kra.
O recorte herda a composição das camadas abaixo dentro do grupo; não
é uma máscara exclusiva da camada imediatamente anterior.

### Interface contextual

A barra **Context controls** apresenta apenas os comandos da ferramenta
ativa. Pincel recebe tamanho e opacidade reais, pincéis, cores, borracha
e estabilizador; seleção recebe selecionar/inverter/limpar/transformar;
texto recebe edição, transformação e acesso às propriedades; transformação,
movimento, cor e assistentes têm suas próprias opções. Ferramentas nativas
ou plugins não classificados conservam Tool Options e Layers.
A antiga barra fixa Quick selection continua disponível no menu de barras
de ferramentas (oculta por padrão nas novas configurações). Nenhum menu,
docker ou ação nativa foi removido. A barra original do Krita continua
disponível, assim como os atalhos e as configurações de interface existentes.
