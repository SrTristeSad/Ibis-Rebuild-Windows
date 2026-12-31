# Referência de experiência artística e matriz de paridade

Pesquisa consolidada em 27/12/2026. Referência observada: capturas do criador, ibisPaint 14.1.8 Windows. Fonte complementar: [índice oficial dos tutoriais](https://ibispaint.com/lecture/index.jsp?lang=en&no=04), com 202 capítulos enumerados na consulta. O índice é um inventário de temas, não prova que todos os recursos estejam disponíveis em todas as plataformas/edições. A pesquisa não inspecionou código proprietário nem executou o aplicativo de referência. Links abaixo são para documentação pública; não importar imagens, ícones, marca ou layouts proprietários.

## Decisão permanente do criador

**Preservar integralmente a camada de simplificação C++ existente e o núcleo Krita fixado em UPSTREAM.lock.** É investimento já realizado, não código descartável. A interface própria C++/Qt deve consumir a API pública do adaptador. Refatorações internas somente quando necessárias, incrementais, com compatibilidade e testes de regressão; não substituir sistemas funcionais para simplificar a tarefa gráfica. Não introduzir outro motor, Lua, WebView ou dependências da interface original do Krita. Não rasterizar textos/objetos implicitamente. Manter os formatos de projetos anteriores legíveis. Não remover ferramentas por decisão estética. A identidade artística definitiva é decisão posterior do criador; usar uma apresentação provisória distinguível, com ergonomia familiar, sem copiar exatamente a interface proprietária.

Ver [PRODUCT_SCOPE.md](PRODUCT_SCOPE.md), [INTERFACE.md](INTERFACE.md), [ADAPTER.md](ADAPTER.md) e [PROJECT_FORMAT.md](PROJECT_FORMAT.md). A documentação de implementação pode estar atrasada; conferir código e testes antes de planejar qualquer alteração.

## 1. Observações do uso real (capturas Windows)

O fluxo é biblioteca → pasta/subpasta → obra → visualização/edição → biblioteca. A obra é o centro da tela, e janelas mostram propriedades quando necessárias. Na galeria há miniaturas, pastas com prévia, seleção, criação, informações, organização, reprodução e exportação. A visualização ampliada não se confunde com editar. A criação por presets considera ilustração, quadrinhos verticais e papel/impressão. Durante o desenho, ferramentas de edição, auxiliares de traço e ações de documento têm responsabilidades diferentes. A janela de camadas pode sobrepor o desenho; não precisa ficar aberta permanentemente. A versão examinada do Rebuild tinha painéis largos, controles permanentes, muitos botões de texto e uma galeria ainda reduzida. O objetivo é corrigir os fluxos, não trocar apenas cores.

## 2. Requisitos de interação e aceitação

Legenda: R = evidência em documentação do Rebuild (não reteste); L = lacuna explícita ou hipótese a verificar; V = validação manual requerida. Nenhuma célula significa 100% concluído. A coluna «teste» descreve resultado observável, não implementação obrigatória de um layout. Itens externos/online e animação permanecem fora da primeira entrega até decisão do criador.

| ID | Capacidade / comportamento | Evidência atual e lacuna | Teste de aceitação |
|---|---|---|---|
| G01 | Galeria local com projetos, miniaturas persistentes e pastas aninhadas | R biblioteca local, grade de largura integral com miniaturas ampliadas, faixa de ações relevantes à seleção, pastas virtuais, miniaturas e movimento múltiplo; V uso prolongado | Criar três níveis de pastas, mover duas obras, fechar/reabrir; ordem e conteúdo persistem |
| G02 | Seleção múltipla, renomear, duplicar, excluir recuperavelmente | R seleção múltipla, renomeação de títulos/pastas, duplicação independente e lixeira virtual; V uso prolongado | Duplicar obra sem compartilhar alterações; recuperar item excluído sem perder camadas |
| G03 | Visualização ampliada, dados da obra, tempo de produção, editar/exportar sem abrir editor | R visualização ampliada, navegação, metadados básicos e exportação independente da versão salva; L tempo de produção | Abrir prévia, navegar obras, exportar e iniciar edição; retornar à mesma pasta |
| G04 | Novo projeto por dimensões, orientação, presets, DPI e importação | R criação/importação a partir da biblioteca, presets de pixels agrupados (ilustração/quadrinhos/papel), prévia proporcional, dimensões e orientação; L DPI persistente | Criar quadrado, paisagem, vertical e A4; dimensões reais e DPI corretos, importar imagem |
| G05 | Salvar/recuperar e retornar à galeria | R recuperação por obra, verificação de gravações, guias por quadro, limite entre faixas e arquivos PAINTA01 (--native-smoke). V interrupção real de energia | Corromper uma obra, preservar a versão recente das demais e reabrir camadas e seleção |
| E01 | Canvas em destaque, painéis retráteis/flutuantes e controles contextuais | R superfície contínua, trilho flutuante agrupado, painéis de propriedades e ações com largura limitada, enquadramento independente da ferramenta, modo desenho e painel sobreposto; V ergonomia | Abrir/fechar propriedades sem alterar zoom, centro, seleção ou ferramenta; testar janela pequena e escala de DPI alta |
| E02 | Zoom sob cursor, deslocamento temporário, rotação de visualização, espelhamento visual, tela cheia | R zoom/pan/F11; L distinguir giro visual de transformação da obra | Navegar com mouse e mesa sem criar traços/histórico; restaurar vista |
| E03 | Acesso direto a ações frequentes, atalhos configuráveis, ajuda e feedback | R navegação compacta, menu com ações originais e atalhos existentes; L personalização | Trocar pincel/borracha, desfazer/refazer e amostrar cor; foco em entrada de texto não aciona atalho indevido |
| P01 | Catálogo com amostras, busca, recentes, favoritos, presets personalizados | R catálogo, presets .kpp, favoritos/recentes | Selecionar preset por prévia; editar variante sem alterar original; persistir favoritos |
| P02 | Pincel/borracha independentes, pressão, tamanho/opacidade, mistura, desfoque | R pintura e seleção em resolução integral (full_resolution e --native-smoke, 8000 × 8000); V mesa física | Alternar ferramentas preservando parâmetros; pressão variável e cancelamento durante traço |
| P03 | Dinâmica, pontas, textura, sensor, suavização e afilamento | R muitos parâmetros e curvas; L acabamento por velocidade/traço, sensores e modos de estabilização | Comparar traço com e sem assistência, manter configuração por pincel; confirmar uma única edição |
| C01 | Cor atual/anterior, paletas, histórico, HSB/RGB/hex, alfa | R seletor, histórico e favoritos; L verificar modos | Ajustar cor, salvar favorito, recuperar cor; distinguir cor alfa da opacidade do pincel |
| C02 | Pipeta temporária e localização da camada sob o cursor | R pipeta; L seleção por conteúdo | Amostrar cor visível sem abandonar pincel; localizar camada contribuinte a partir da obra |
| B01 | Balde normal, referência atual/mesclada/específica, tolerância e expansão/fechamento de lacunas | R preenchimento nativo com referência atual, específica ou mesclada e fechamento ajustável (native_gaps, gap-bucket.png). V contornos irregulares em obras grandes | Colorir camada abaixo do lineart sem danificar linhas; testar lacuna e borda sem vazamento |
| B02 | Preenchimento/borracha por região contornada e preenchimento contínuo | L verificar | Contornar região e preencher; apagar somente região pretendida; desfazer restaura |
| S01 | Seleções retangular, elíptica, poligonal, laço, varinha e cor semelhante | R formas do Laço, inversão e interseção com Varinha e Intervalo de cores no Paint (selection_outlines, lasso-shapes.png). R fechamento de lacunas na Varinha contínua (native_gaps, gap-wand.png) | Criar, somar/subtrair/intersectar, inverter; pincel respeita máscara |
| S02 | Expandir/contrair/suavizar máscara; pintar a seleção separadamente | R expansão, contração, suavização, pincel e borracha na máscara (selection_brush, selection-brush.png). V pressão em mesa física | Seleção fina expandida/contraída; pincel/borracha editam máscara sem pintar arte |
| T01 | Movimento, escala, rotação, espelho, perspectiva e malha | R nativos, prévias limitadas; L desempenho e malha configurável | Arrastar, cancelar, aplicar; preservar seleção e histórico; avaliar telas grandes |
| T02 | Transformar alvo ativo ou conjunto de camadas/grupo | R camada ou seleção; L grupos/alvos múltiplos | Transformar grupo sem modificar camada não selecionada ou achatar objetos |
| L01 | Camadas por identidade, miniatura, ordem, visibilidade, opacidade e nome | R miniaturas, metadados por linha, olho independente, reordenação por alça e menu contextual | Reordenar dezenas de camadas; seleção segue identidade, não índice; miniaturas corretas |
| L02 | Mesclagem, recorte, proteção alfa e edição, solo | R recorte/alfa, controles contextuais e slider com confirmação; L semântica de recorte em grupos, solo, proteção geral e prévia ao arrastar opacidade | Recortar com várias camadas abaixo e grupos; verificar resultado; proteger e restaurar visibilidade |
| L03 | Grupos/pastas de camadas, duplicação, mesclar, rasterizar explicitamente | R duplicar; L grupos e comandos | Agrupar e transformar; duplicar grupo independente; rasterização requer confirmação e é reversível |
| L04 | Efeitos não destrutivos e tipos de camada identificáveis | R 76 ajustes persistentes, máscaras por seleção e variantes de canal, difusão e nitidez em --native-smoke (adjustment-mask.png). R retícula por camada (screen_tone, screentone-editor.png). V ergonomia em alta resolução | Ajuste acima de duas camadas, reabrir parâmetros, ocultar e variar intensidade; salvar/reabrir |
| L05 | Selecionar conteúdo opaco, limpar, importar imagem, exportar camada | R alguns comandos; L verificar conjunto | Criar máscara a partir de alfa; exportar PNG transparente de uma camada; importar sem alterar demais |
| X01 | Texto/forma como objetos independentes dentro de vetor | R coleção nativa, seleção contextual mesmo em sobreposição, inserção explícita, duplicação e exclusão do objeto, transformação individual, ordem na camada | Criar três diálogos numa camada; selecionar um pelo canvas; editar sem afetar os outros; salvar e reabrir |
| X02 | Tipografia contextual, prévia, cor, contorno, alinhamento, tamanhos e espaçamento | R editor com abas, peso, contorno, alinhamento, espaçamento, fundo/margens e prévia nativa; R escrita vertical nativa, negrito/itálico/cor e limpeza de estilo por trecho no Paint (span_flow, span-canvas.png); R caixas com largura horizontal e altura vertical independentes, quebra automática e colunas nos dois sentidos no Paint (text_flow, vertical_flow, vertical-canvas.png). R fonte, tamanho e contorno por trecho (extended_spans, span-details-canvas.png). V substituição de fontes entre computadores | Editar caixa de fala com contorno e margem; mover/girar/escalar, alterar conteúdo depois |
| X03 | Caminhos vetoriais e traços editáveis, múltipla seleção, nós/tangentes | R formas e Bézier v6; L traços livres vetoriais, inserção/exclusão de nós | Redimensionar e alterar caminho sem degradar ou rasterizar; testar seleção de objetos sobrepostos |
| M01 | Quadros de quadrinhos, divisão, espaços, estilo, alças e recorte | R divisão convexa, vértices, seleção e máscaras vinculadas a camadas raster no Paint (panel_mask e --native-smoke). V ergonomia com mesa | Dividir quadro e desenhar sem invadir vizinho; modificar contorno mantendo organização |
| M02 | Balões, retículas, linhas cinéticas, papel, referências e impressão | R retículas de pontos, quadrados, linhas e linhas cruzadas. L fluxo completo de impressão | Criar página de tirinha com texto, quadros, balões e exportar resolução de impressão |
| A01 | Réguas e simetria como auxiliares do pincel, guias manipuláveis | R reta/paralelas/perspectiva/reflexões; L curva, elipse, radial, caleidoscópio e repetição | Desenhar com pincel escolhido em cada guia; desligar sem alterar pixels existentes |
| A02 | Formas geométricas e biblioteca de materiais de origem autorizada | R formas raster/vetor; L biblioteca, balões e padrões | Inserir material manipulável, ajustar posição e confirmar; cancelar sem vestígios |
| A03 | Janela de referência separada e grade/visualização | L verificar | Abrir referência local e navegar nela sem mexer no canvas; ocultar e reabrir |
| F01 | Filtros por finalidade com parâmetros, intensidade, prévia, confirmar/cancelar | R prévia e filtros; L cobertura e resposta em telas grandes | Deslizar intensidade, cancelar sem histórico, aplicar uma vez em seleção |
| F02 | Canetas especiais por operação: deformação, seleção preenchida/apagada, clonagem | R deformação/clone; L modos restantes | Empurrar/expandir/encolher; definir origem de clone; cancelar; preservar demais camadas |
| H01 | Desfazer/refazer de pixels, vetor, seleção e estrutura | R histórico nativo; L testes de regressão em UI | Seis operações heterogêneas; desfazer e refazer mantendo IDs, texto, ordem e pixels |
| H02 | Registro de produção, reprodução e recuperação de estado passado | L histórico em memória não equivale a replay | Reabrir após salvar, reproduzir processo e recuperar uma versão como novo projeto; não confundir vídeo com histórico editável |
| D01 | Tamanho da tela versus reamostragem, corte e origem | L verificar API e UI | Aumentar bordas sem distorcer arte; reamostrar separadamente; salvar |
| D02 | Exportar PNG/JPEG/WebP/PSD sem perder projeto fonte | R formatos; PSD restrito; L impressão/cores e fidelidade | Exportar com/sem transparência; avisar sobre estruturas perdidas; abrir fonte intacta |
| O01 | Nuvem, galeria pública, materiais/pincéis online | Futuro, requer infraestrutura própria | Sem botões falsos nem dependência online para desenhar |
| O02 | Animação quadro a quadro, onion skin, FPS, timeline e áudio/vídeo | R persistência das faixas de desenho, guias e limite de memória. V fluxos completos de áudio e vídeo | Testar edições em duas faixas, recusar excesso e reabrir o projeto |

## 3. Catálogo de aprofundamento documental

O índice oficial foi examinado como mapa de cobertura; capítulos devem ser abertos individualmente antes de implementar seus detalhes. A lista abaixo agrupa funcionalidades por intenção artística em vez de replicar estrutura de menus proprietária.

- Galeria e arquivo: [criação e canvas](https://ibispaint.com/lecture/index.jsp?no=03), [pastas](https://ibispaint.com/lecture/index.jsp?no=193), [visualização](https://ibispaint.com/lecture/index.jsp?no=20), [exportação](https://ibispaint.com/lecture/index.jsp?no=206). A exportação tem opções específicas ao formato; PSD pode achatar ou preservar camadas, dependendo do contexto. A nossa fonte editável continua .rebuild.
- [Controles e ferramentas](https://ibispaint.com/lecture/index.jsp?no=04), [atalhos Windows](https://ibispaint.com/lecture/index.jsp?no=167), [visualização](https://ibispaint.com/lecture/index.jsp?no=168), [configurações](https://ibispaint.com/lecture/index.jsp?no=81), [referências](https://ibispaint.com/lecture/index.jsp?no=166). Estudar atalhos de pan, zoom, rotação de vista, cor temporária e ajuste rápido de espessura; referências têm navegação própria. Painéis não devem alterar inadvertidamente o documento.
- [Camadas](https://ibispaint.com/lecture/index.jsp?no=156), [grupos](https://ibispaint.com/lecture/index.jsp?no=135), [seleção](https://ibispaint.com/lecture/index.jsp?no=24), [localização da camada por conteúdo](https://ibispaint.com/lecture/index.jsp?no=195), [ajuste não destrutivo](https://ibispaint.com/lecture/index.jsp?no=173). Verificar disponibilidade contextual de operações; uma camada de ajuste deve ser editável mesmo após confirmação.
- [Texto](https://ibispaint.com/lecture/index.jsp?no=37), [vetores](https://ibispaint.com/lecture/index.jsp?no=191), [rasterização](https://ibispaint.com/lecture/index.jsp?no=95), [quadros](https://ibispaint.com/lecture/index.jsp?no=38), [fluxo de mangá](https://ibispaint.com/lecture/index.jsp?no=185). Texto e vetor não são sinônimos: a decisão de armazenar vários textos na camada vetorial é requisito específico do Rebuild. A referência prevê estilo, espaçamento, fundo, ordem e escrita vertical; traços vetoriais têm restrições distintas de raster.
- [Pincéis](https://ibispaint.com/lecture/index.jsp?no=118), [personalização](https://ibispaint.com/lecture/index.jsp?no=104), [estabilizador](https://ibispaint.com/lecture/index.jsp?no=50), [cores](https://ibispaint.com/lecture/index.jsp?no=11), [balde](https://ibispaint.com/lecture/index.jsp?no=82), [transformação](https://ibispaint.com/lecture/index.jsp?no=154), [liquefação](https://ibispaint.com/lecture/index.jsp?no=138). Não exigir algoritmos idênticos; mapear efeitos por finalidade e explicar diferenças nativas.
- Inventário de filtros (índice oficial, capítulos 99–174): correção tonal e cromática, curvas/níveis, extração de linhas, mapas de gradiente; desfoques óptico/direcional/radial e nitidez; contorno, brilho, sombra, relevo, extrusão; gradientes, linhas dinâmicas, nuvens; efeitos artísticos, ruído, aberração cromática, pixelização, padrões de pontos, deformações, molduras. Comparar cada efeito à disponibilidade nativa, categorizar equivalente direto, aproximação útil, ausente ou dependente de serviço. Efeitos inteligentes/IA não são promessa de implementação.
- [Recuperação de estados pela reprodução](https://ibispaint.com/lecture/index.jsp?no=188): reconstruir uma obra antiga como projeto separado é comportamento diferente do histórico de sessão. Não prometer isso só por existir Ctrl+Z.
- [Animação](https://ibispaint.com/lecture/index.jsp?no=182): sequência de quadros, reprodução, onion skin e FPS; índice também descreve modo vídeo e áudio. Registrar como referência futura, respeitando a decisão de separar animação do editor principal.

## 4. Estratégia de implementação incremental (proposta, não autorização para reescrever)

1. Congelar linha de base: confirmar UPSTREAM.lock, API de Document, versões de projeto, testes existentes, capacidade de restaurar obras e objetos. Não remover funções para rearranjar a UI.
2. Implementar navegação e galeria local sobre persistência já existente. A interface deve preservar estado da sessão e impedir perda de dados, inclusive em obras sem nome.
3. Melhorar workspace centrado no canvas, propriedades contextuais e ações de camada reutilizando comandos atuais. Não redesenhar motor.
4. Validar texto e vetor no cenário de quadrinhos; garantir múltiplos objetos, seleção direta, edição tipográfica e comportamento após reabertura.
5. Completar lacunas comprovadas por testes (camadas/grupos, preenchimento, guias, referências, exportação, ajustes), uma por vez, ampliando o adaptador apenas quando indispensável.
6. Avaliar funções futuras (gravação/replay, publicação online, animação) separadamente. Não deslocar foco da primeira experiência de edição.
7. Em toda mudança funcional: testes do adaptador, arquitetura, UI e Windows; validar gestos e captura real em resoluções distintas; registrar limitações e confirmar commit. Documentação somente não justifica novo instalador.

## 5. Método de avaliação

Cada ID deve ter estado separado: não auditado, ausente, parcialmente implementado, funcional testado, ergonomia validada no Windows. Anotar evidência (commit, teste, captura, passos e resultado). Só marcar um requisito satisfeito se comportamento, cancelamento, histórico/persistência pertinentes e acesso na UI estiverem validados. Não contar botões nem APIs como ferramentas completas. Definir denominador (escopo local aprovado) antes de calcular porcentagem; nenhuma pontuação atual foi medida. Meta desejada pelo criador: 95% ou mais de familiaridade funcional, não um número inventado nem equivalência visual exata.

A documentação atual indica que o adaptador já realiza operações relevantes com Krita nativo, inclusive texto múltiplo, formas, curvas, pincéis e projeção. As lacunas listadas são hipóteses de auditoria a confirmar e não justificam descartar código. Não confundir diferenças intencionais (algoritmos, formatos próprios, identidade posterior) com falhas de interoperabilidade.


## Regressões de salvamento da auditoria

O teste nativo do Windows usa diretórios temporários e o leitor da aplicação.
As mensagens abaixo identificam os casos no log de execução.

| Fluxo | Evidência em `--native-smoke` |
| --- | --- |
| G01, G02, G05 | `PASS save gallery capacity` passa de 9.999 para 10.000 entradas, recusa acréscimos com item na lixeira e reabre o índice. |
| L01, L03 | `PASS save layers` cria a camada 2.048 pelo canvas e verifica seleção, histórico, camada ativa e leitura após a recusa seguinte. |
| X03, L03 | `PASS save vectors` verifica o orçamento de nós e a duplicação de pasta com 2.048 ou 2.049 formas. |
| X01, X02 | `PASS save text` verifica digitação, colagem de emoji, seleção e estilo na fronteira de 100.000 unidades. |
| M01, D01 | `PASS save panels` amplia uma borda de 100 para 300 px e compara vínculos de recorte, vértices e pixels PNG após reabrir JSON e PAINTA01. |
| G05, H01 | `PASS save isolation` força falhas em obra existente, obra nova e escrita do índice. A recuperação independente também testa a retenção da edição inválida e a releitura da obra válida. |

A simulação bloqueia a gravação do índice de reserva em diretório temporário.
Falta de espaço em volume real e queda de energia continuam casos de ensaio manual.
