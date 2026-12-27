# Interface própria — primeira etapa

A interface é um aplicativo Qt Widgets em C++17. Ela consome exclusivamente a
API pública de `rebuild::Document`; o código original do Krita permanece
imutável. O visual é independente, com barra de ferramentas à esquerda,
controles contextuais no topo, área de desenho central e painel de camadas/
histórico à direita.

## Fluxo implementado

- Pincel, borracha, conta-gotas, preenchimento e cor atual; histórico de cores
  da sessão e favoritos persistentes.
- Catálogo de pincéis nativos aberto sob demanda, favoritos, tamanho,
  opacidade e estabilização. Eventos de tablet fornecem pressão ao motor
  de presets nativos; o pincel básico ainda usa o traço geométrico.
- Zoom sob o cursor, ajuste à janela, deslocamento com botão central ou
  ferramenta Navegar. Feedback durante o gesto é temporário; o motor nativo
  aplica o traço ao soltar o ponteiro.
- Lista de camadas com miniaturas, visibilidade, ordem, nome, opacidade,
  mesclagem, recorte e bloqueio alfa; texto identificado por T e editável
  com duplo clique ou botão dedicado.
- Texto com fonte, cor, contorno, alinhamento, peso, espaçamento, escala e
  rotação. Arrastar com Mover altera a posição da camada de texto.
- Seleção retangular, inversão, seleção total, cancelamento, movimento e
  diálogo de escala/rotação; contorno exibido como caixa delimitadora.
- Réguas, perspectiva e simetria configuráveis; guias visíveis no canvas.
- Filtros com parâmetros e prévia temporária no canvas; confirmar aplica
  a operação, cancelar restaura a projeção anterior.
- Desfazer/refazer e histórico navegável; novo projeto com dimensão escolhida,
  abrir/salvar .rebuild, recuperação automática de projetos já nomeados,
  abrir/importar/exportar PNG, JPEG, WebP e PSD dentro dos limites do adaptador.

## Próximos passos

A meta é paridade de fluxo, não reprodução visual de outra aplicação.
Ainda faltam a edição de texto com alças gráficas de rotação/escala, lasso
e outras seleções, visualização exata de máscaras não retangulares,
gerenciamento mais avançado de pincéis, pintura incremental nativa durante
o gesto, atalhos configuráveis, ajustes de ergonomia e teste físico com
mesa digitalizadora no Windows. Não há instalador independente nesta etapa.

A CI compila `rebuild-studio`, executa a suíte do adaptador e um teste de
interação gráfica offscreen (`rebuild-ui-smoke`). O teste abre a janela,
faz um traço por eventos de ponteiro, desfaz/refaz, cria e recorta camadas,
seleciona/inverte e cria texto por meio do diálogo. Isso não substitui
testes manuais em diferentes resoluções e com hardware real.
